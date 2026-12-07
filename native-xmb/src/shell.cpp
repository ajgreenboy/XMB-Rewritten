#include "shell.h"
#include "game_badge.h"
#include "busy_escape.h"
#include "desktop_entry.h"
#include "psn_pages.h"
#include "friends_ui.h"
#include "pending_installers.h"
#include "diagnostics.h"
#include "player_chrome.h"
#include "elevation.h"
#include "display_mode.h"
#include "notify_overlay.h"
#include "glyphs.h"
#include "service_icons.h"
#include "system_power.h"
#include "coldboot.h"
#include <QPainter>
#include "settings_menu.h"
#include "save_data.h"
#include "trophy_data.h"
#include "steam_achievements.h"
#include "autostart.h"
#include "media_controls.h"
#include <QApplication>
#include "assets.h"
#include "catalog.h"
#include "xmbml_view.h"
#include "game_capture.h"
#include "launch_cover.h"
#include "host.h"
#include "p3t.h"
#ifdef XMB_USE_RUST_EDGE
#include "image_decode_rust.h"
#endif
#include "steam_library.h"
#include "steam_artwork.h"
#include "rawg_artwork.h"
#include "imported_art.h"
#include "logo_tiles.h"
#include "imported_art_match.h"
#include "steam_collections.h"
#include "steam_overrides.h"
#include "steam_downloads.h"
#include "seerr_config.h"
#include "steam_sort.h"
#include "steamcmd.h"
#include "steam_quit.h"
#include "web_adopt.h"
#include "web_launch.h"
#include <QDesktopServices>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QMediaMetaData>
#include <QMediaFormat>
#include <QCryptographicHash>
#include <QJsonObject>
#include <QJsonDocument>
#include <QVideoSink>
#include <QVideoFrame>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QProcess>
#include <QSet>
#include <QDirIterator>
#include <QSysInfo>
#include <QUrl>
#include <QImageReader>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QLoggingCategory>
#include <QDateTime>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QTransform>
#include "musicvis.h"
#include <algorithm>
#include <functional>
#include "boot_profile.h"
#include <limits>

namespace xmb {
namespace {
// What Cross says on a row this build lists but cannot act on. One sentence per row that is really different: the
// rows that used to share one line are not unavailable for the same reason. Every other row keeps the generic line.
QString unavailableReason(const QString& id) {
    if(id==QLatin1String("signin"))return xmb::psn::notConnectedText();
    if(id==QLatin1String("trophy"))return QObject::tr("There are no trophies to show. Trophies come from the achievements of the Steam account signed in on this PC and from RPCS3 games.");
    if(id==QLatin1String("store"))return QObject::tr("The PlayStation Store is not part of this application. PC games are under Game, in the Steam folder.");
    if(id==QLatin1String("manual"))return QObject::tr("The online instruction manuals were pages on Sony's servers and are not part of this application.");
    if(id==QLatin1String("premo"))return QObject::tr("Remote Play links a PlayStation 3 to a PSP or PS Vita. There is no PlayStation 3 here to connect to.");
    if(id==QLatin1String("browser"))return QObject::tr("This application has no web browser of its own. A website can be added as a web app, which opens in its own browser window.");
    if(id==QLatin1String("services"))return QObject::tr("My Channels listed TV and video services from PlayStation Network, which this application does not connect to. Services you add yourself are listed in this column.");
    if(id==QLatin1String("add"))return QObject::tr("Adding a friend needs PlayStation Network, which this application does not connect to. Discord friends are listed in this column instead.");
    if(id==QLatin1String("chatroom")||id==QLatin1String("chat"))return QObject::tr("Chat needs PlayStation Network, which this application does not connect to.");
    if(id==QLatin1String("create"))return QObject::tr("Messages need PlayStation Network, which this application does not connect to.");
    if(id==QLatin1String("kensaku"))return QObject::tr("Internet Search ran inside the PS3 Internet Browser, which this application does not have.");
    return QObject::tr("This feature is not available in the native recreation yet.");
}
Entry item(QString id,QString title,QString texture,QString container="explore_plugin_full",Action action=Action::Unavailable,QString value={}) {
    return {std::move(id),std::move(title),{},std::move(container),std::move(texture),action,std::move(value)};
}
// PARAM.SFO (PSF): "\0PSF", version, key table offset @8, data table offset @12, entry count @16, then 16-byte
// entries {u16 key offset, u16 format, u32 length, u32 max length, u32 data offset}; all little-endian.
QHash<QString,QString> readSfo(const QString& path) {
    QFile file(path);QHash<QString,QString> values;
    if(!file.open(QIODevice::ReadOnly))return values;
    const QByteArray d=file.readAll();
#ifdef XMB_USE_RUST_EDGE
    image_rust::parseSfo(d,values);
    return values;
#else
    if(d.size()<20 || !d.startsWith(QByteArray("\0PSF",4)))return values;
    const auto u16=[&](qsizetype at){return at+2<=d.size()?quint32(quint8(d[at])|quint8(d[at+1])<<8):0u;};
    const auto u32=[&](qsizetype at){return at+4<=d.size()?quint32(u16(at)|u16(at+2)<<16):0u;};
    const quint32 keys=u32(8),data=u32(12),count=std::min<quint32>(u32(16),256);
    for(quint32 i=0;i<count;++i) {
        const qsizetype e=20+qsizetype(i)*16;
        const quint32 keyAt=keys+u16(e),format=u16(e+2),length=u32(e+4),dataAt=data+u32(e+12);
        if(keyAt>=quint32(d.size()) || dataAt+length>quint32(d.size()))continue;
        const QString key=QString::fromLatin1(d.constData()+keyAt);
        if(format==0x0204 || format==0x0004)values.insert(key,QString::fromUtf8(d.constData()+dataAt,int(length)).remove(QChar(0)));
        else if(format==0x0404)values.insert(key,QString::number(u32(dataAt)));
    }
    return values;
#endif
}
}
// ---- Resume points and Continue Watching ---------------------------------------------------------
// One preferences string holds them, so they survive a restart without a second state file:
//   {"<id>": {"path": "...", "ms": 8768, "dur": 20000, "title": "...", "at": 1761...}}
// id is the first 24 hex characters of the SHA-1 of the path, i.e. exactly the key the earlier build's
// {"<id>": milliseconds} map used. That is why an upgraded data directory can still be matched: the id
// is unchanged, only the value grew from a number into a record that remembers enough to be *listed*.
// A record with an empty path is a legacy entry whose file has not been found yet; it is never listed,
// and migrateResumePoints() either fills its path in or drops it with the reason in the log.
// A finished file is removed (EndOfMedia) and a position inside the existing thresholds is not stored,
// so the map only ever holds titles that are genuinely half-watched.
namespace {
constexpr int kResumeMapLimit=64;                 // the cap the map has always had; only the eviction is smarter
constexpr int kContinueRowLimit=20;               // what the Continue Watching page lists
constexpr qint64 kContinueMaxAgeSeconds=30*86400; // older than this is left off the page
constexpr int kResumePathLimit=512;               // 64 records of this size stay inside Preferences' bound
constexpr int kResumeTitleLimit=200;
QString resumeIdFor(const QString& path) {
    return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(),QCryptographicHash::Sha1).toHex().left(24));
}
QJsonObject resumeMap(const QString& json) {
    const auto document=QJsonDocument::fromJson(json.toUtf8());
    return document.isObject()?document.object():QJsonObject{};
}
QString resumeJson(const QJsonObject& map) {
    return QString::fromUtf8(QJsonDocument(map).toJson(QJsonDocument::Compact));
}
qint64 resumeSecondsNow() { return QDateTime::currentSecsSinceEpoch(); }
// The stored milliseconds of one entry, in either shape: a record's "ms" or the old bare number.
qint64 resumeMilliseconds(const QJsonValue& value) {
    const double ms=value.isObject()?value.toObject().value("ms").toDouble(0):value.toDouble(0);
    return std::isfinite(ms)&&ms>0?qint64(ms):0;
}
QJsonObject resumeRecord(const QString& path,qint64 positionMs,qint64 durationMs,const QString& title,qint64 at) {
    QJsonObject record;
    if(!path.isEmpty())record.insert("path",path.left(kResumePathLimit));
    record.insert("ms",double(positionMs));
    if(durationMs>0)record.insert("dur",double(durationMs));
    if(!title.trimmed().isEmpty())record.insert("title",title.trimmed().left(kResumeTitleLimit));
    record.insert("at",double(at));
    return record;
}
// One remembered item, newest first. A record that has no path yet sorts last and is never listed.
struct ResumePoint { QString id,path,title; qint64 ms=0,dur=0,at=0; };
QVector<ResumePoint> resumePoints(const QJsonObject& map) {
    QVector<ResumePoint> points;
    points.reserve(map.size());
    for(auto it=map.begin();it!=map.end();++it) {
        if(!it.value().isObject())continue;   // a legacy number that has not been migrated: no path to show
        const auto record=it.value().toObject();
        ResumePoint point;
        point.id=it.key();
        point.path=record.value("path").toString();
        point.title=record.value("title").toString();
        point.ms=qint64(record.value("ms").toDouble(0));
        point.dur=qint64(record.value("dur").toDouble(0));
        point.at=qint64(record.value("at").toDouble(0));
        points.push_back(std::move(point));
    }
    std::stable_sort(points.begin(),points.end(),[](const ResumePoint& left,const ResumePoint& right){
        return left.at>right.at;   // newest first; an entry with no time (at 0) falls to the end
    });
    return points;
}
// Keeps the map bounded exactly as before (64 entries) but evicts the least recently updated record
// instead of whichever key happened to sort first, so the newest Continue Watching list survives.
void boundResumeMap(QJsonObject& map,QStringList* evicted=nullptr) {
    while(map.size()>kResumeMapLimit) {
        QString oldest;qint64 oldestAt=std::numeric_limits<qint64>::max();
        for(auto it=map.begin();it!=map.end();++it) {
            const auto at=qint64(it.value().toObject().value("at").toDouble(0));
            if(oldest.isEmpty() || at<oldestAt){oldest=it.key();oldestAt=at;}
        }
        if(oldest.isEmpty())break;
        map.remove(oldest);
        if(evicted)*evicted<<oldest;
    }
}
// Resolves pathless (legacy) ids back to files by hashing the playable files under the configured
// media libraries with the same truncation the writer used, so a match is exact and not a guess.
// Bounded twice - 5000 files and 12 levels - and it stops as soon as every wanted id is found, so an
// upgrade cannot turn the start-up into a full library scan.
QHash<QString,QString> resolveResumePaths(const QSet<QString>& wanted,const QStringList& roots,
                                          int& scanned,bool& capped) {
    static const QSet<QString> suffixes{QStringLiteral("mp4"),QStringLiteral("mkv"),QStringLiteral("avi"),
        QStringLiteral("mov"),QStringLiteral("webm"),QStringLiteral("m4v"),QStringLiteral("mpg"),
        QStringLiteral("mpeg"),QStringLiteral("wmv"),QStringLiteral("ts"),QStringLiteral("m2ts"),
        QStringLiteral("mp3"),QStringLiteral("flac"),QStringLiteral("wav"),QStringLiteral("m4a"),
        QStringLiteral("ogg"),QStringLiteral("aac"),QStringLiteral("wma"),QStringLiteral("opus")};
    constexpr int kFileLimit=5000,kDepthLimit=12;
    QHash<QString,QString> found;
    QSet<QString> remaining=wanted,visited;
    scanned=0;capped=false;
    std::function<void(const QString&,int)> walk=[&](const QString& directory,int depth) {
        if(remaining.isEmpty() || capped || depth>kDepthLimit || scanned>=kFileLimit)return;
        const auto canonical=QFileInfo(directory).canonicalFilePath();
        const QString key=canonical.isEmpty()?QDir::cleanPath(directory):canonical;
        if(visited.contains(key))return;    // a directory link back up the tree cannot loop
        visited.insert(key);
        const QDir dir(key);
        for(const auto& info:dir.entryInfoList(QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot)) {
            if(capped || remaining.isEmpty())return;
            if(info.isDir()) {
                if(info.isSymLink() && info.canonicalFilePath().isEmpty())continue;
                walk(info.absoluteFilePath(),depth+1);
                continue;
            }
            if(!info.isFile() || !suffixes.contains(info.suffix().toLower()))continue;
            if(scanned>=kFileLimit){capped=true;return;}
            const QString path=QDir::cleanPath(QDir::fromNativeSeparators(info.absoluteFilePath()));
            ++scanned;
            const QString id=resumeIdFor(path);
            if(!remaining.remove(id))continue;
            found.insert(id,path);
        }
    };
    for(const auto& root:roots)if(!remaining.isEmpty())walk(root,0);
    return found;
}
}
QString Shell::emulatorPath() const {
    const QDir root(QDir(assets_.hddRoot()).absoluteFilePath(".."));
    for(const QString& name:{QStringLiteral("rpcs3.exe"),QStringLiteral("rpcs3")})
        if(const QFileInfo exe(root.filePath(name));exe.isFile())return exe.absoluteFilePath();
    return {};
}
void Shell::addInstalledApps() {
    // Installed content in dev_hdd0/game (PARAM.SFO + ICON0.PNG), listed in the category its CATEGORY code belongs to,
    // as the firmware's category XMBML queries do (e.g. category_network.xml "gameDir"): games under Game, network
    // applications such as Information Board or Life with PlayStation under Network. Disc copies RPCS3 has in its
    // game list (config/games.yml, "TITLE_ID: folder") join the Game column.
    //
    // A title with USRDIR/EBOOT.BIN starts in the RPCS3 that owns this dev_hdd0. Following MaXMB (MIT, src-tauri/src/
    // ps3.rs): a title in RPCS3's list starts by Title ID ("%RPCS3_GAMEID%:<id>"), so RPCS3 uses its own licences and
    // installed data; any other by its EBOOT.BIN, since RPCS3 refuses a bare game folder.
    static const QHash<QString,QString> categoryFor{{"HG","game"},{"DG","game"},{"1P","game"},{"2P","game"},{"MN","game"},{"PE","game"},
        {"CB","network"},{"WT","network"},{"AT","tv"},{"AV","video"},{"BV","video"},{"AM","music"},{"AP","photo"}};
    const bool emulator=!emulatorPath().isEmpty();
    QHash<QString,QString> listed; // Title ID -> folder, from RPCS3's games.yml
    {
        const QDir root(QDir(assets_.hddRoot()).absoluteFilePath(".."));
        for(const QString& name:{QStringLiteral("config/games.yml"),QStringLiteral("games.yml")}) {
            QFile file(root.filePath(name));
            if(!file.open(QIODevice::ReadOnly|QIODevice::Text))continue;
            for(const auto& raw:QString::fromUtf8(file.readAll()).split('\n')) {
                const int colon=raw.indexOf(':');
                if(colon<=0)continue;
                const QString id=raw.left(colon).trimmed().remove('"').remove('\'').toUpper();
                QString path=raw.mid(colon+1).trimmed().remove('"').remove('\'');
                if(id.isEmpty() || path.isEmpty())continue;
                if(QDir::isRelativePath(path))path=root.filePath(path);
                listed.insert(id,QDir::cleanPath(path));
            }
            break;
        }
    }
    const auto add=[&](const QString& folder,const QString& content,bool discCopy) {
        const auto sfo=readSfo(QDir(content).filePath("PARAM.SFO"));
        const auto target=categoryFor.value(sfo.value("CATEGORY"));
        if(target.isEmpty() || sfo.value("TITLE").isEmpty())return;
        const QString id=sfo.value("TITLE_ID",QFileInfo(folder).fileName()).trimmed().toUpper();
        const QString eboot=QDir(content).filePath("USRDIR/EBOOT.BIN");
        const bool bootable=QFileInfo(eboot).isFile() || (discCopy && listed.contains(id));
        for(auto& category:categories_) {
            if(category.id!=target)continue;
            const QString icon=QDir(content).filePath("ICON0.PNG");
            const QString details=sfo.value("TITLE")+"\n\n"+id+"  "+sfo.value("APP_VER",sfo.value("VERSION"));
            auto entry=item("app:"+id+":"+QFileInfo(folder).fileName(),sfo.value("TITLE"),QFileInfo::exists(icon)?icon:QString("game_tex_default_ps3"),
                QFileInfo::exists(icon)?QString("file"):QString("explore_plugin_full"),Action::Information,
                details+(emulator?"\nThis title has no EBOOT.BIN to start.":"\nNo RPCS3 executable was found next to dev_hdd0, so it cannot be started."));
            const QString pic1=QDir(content).filePath(QStringLiteral("PIC1.PNG"));
            if(QFileInfo(pic1).isFile())entry.backgroundPath=pic1;
            entry.previewAudioPath=findPreviewAudio(content);
            entry.gameTile=true;
            if(emulator && bootable){entry.action=Action::Launch;entry.value=listed.contains(id)?"%RPCS3_GAMEID%:"+id:eboot;}
            category.entries.push_back(std::move(entry));
        }
    };
    const QDir games(QDir(assets_.hddRoot()).filePath("game"));
    QSet<QString> seen;
    for(const auto& folder:games.entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name)) {
        seen.insert(QDir::cleanPath(folder.absoluteFilePath()).toLower());
        add(folder.absoluteFilePath(),folder.absoluteFilePath(),false);
    }
    for(auto it=listed.cbegin();it!=listed.cend();++it) {
        QString folder=it.value();
        if(folder.endsWith('/'))folder.chop(1);
        if(seen.contains(folder.toLower()) || !QFileInfo(folder).isDir())continue;
        seen.insert(folder.toLower());
        const QString content=QFileInfo(QDir(folder).filePath("PS3_GAME/PARAM.SFO")).isFile()?QDir(folder).filePath("PS3_GAME"):folder;
        add(folder,content,true);
    }
}
// dev_hdd0 trophy and game-data pages (trophy_data.h). The rows come from a filesystem scan that also decodes
// ICON0/TROP*.PNG, so it runs on a worker: the page is pushed empty with the busy state up (the same page_busy a
// folder scan raises) and filled when the scan lands. A page the user has already left is matched by identity
// and the late result is dropped. Nothing here touches Assets on the worker (its RCO text cache is GUI state).
void Shell::openHddPage(const QString& title,std::function<QVector<Entry>(QString*)> build,
                        const QString& emptyTitle,const QString& emptyText) {
    if(pages_.size()>=32)return;
    Page page;page.title=title;page.identity=++pageIdentityCounter_;
    const quint64 identity=page.identity;
    pages_.push_back(std::move(page));
    loading_=true;status_=assets_.text("explore_plugin_full","msg_wait",QObject::tr("Please wait..."));
    qInfo().noquote()<<QStringLiteral("busy: page_busy raised (dev_hdd0 scan) page=\"%1\"").arg(title);
    using Result=QPair<QVector<Entry>,QString>;
    auto* watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,identity,emptyTitle,emptyText]{
        Result result=watcher->result();watcher->deleteLater();
        if(pages_.isEmpty() || pages_.last().identity!=identity)return;   // the user left the page first
        loading_=false;status_.clear();
        if(result.first.isEmpty()) {
            pages_.removeLast();
            showMessage(emptyTitle,emptyText,MessageKind::Page);
            emit changed();
            return;
        }
        auto& top=pages_.last();
        if(!result.second.isEmpty())top.title=result.second;
        top.entries=std::move(result.first);top.selection=0;
        qInfo().noquote()<<QStringLiteral("hdd: page \"%1\" filled with %2 row(s)").arg(top.title).arg(top.entries.size());
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([build=std::move(build)]{QString pageTitle;auto rows=build(&pageTitle);return Result(std::move(rows),pageTitle);}));
    emit changed();
}
// The collection also lists the Steam account's achievements as trophies (steam_trophy_shell.cpp); the page is tagged
// so the keyless rarity and icon downloads it starts can rebuild it in place when they land.
void Shell::openTrophyCollection() {
    const QString title=assets_.text("explore_category_psn","msg_trophies",tr("Trophy Collection"));
    const auto source=steamTrophySource();
    const int before=pages_.size();
    openHddPage(title,[root=assets_.hddRoot(),source](QString*){return trophyCollectionRowsAt(root,source);},
                title,unavailableReason(QStringLiteral("trophy")));
    if(pages_.size()>before)pages_.last().trophyKey=QStringLiteral("collection");
    if(trophyFetch_)trophyFetch_->fetchRarity(steamUserStatsFiles(source.steamRoot,source.steamId64).keys());
}
void Shell::openTrophySet(const QString& setKey) {
    const QString hidden=assets_.text("explore_category_psn","msg_trophy_hidden",tr("Hidden Trophy"));
    const int before=pages_.size();
    openHddPage(assets_.text("explore_plugin_full","msg_trophy_collection",tr("Trophy Collection")),[root=assets_.hddRoot(),setKey,hidden,source=steamTrophySource()](QString* pageTitle){return trophySetRowsAt(root,setKey,hidden,pageTitle,source);},
                assets_.text("explore_plugin_full","msg_trophy_collection",tr("Trophy Collection")),tr("No trophies were found in this set."));
    if(pages_.size()>before)pages_.last().trophyKey=setKey;
    if(QString appId;isSteamTrophySetKey(setKey,&appId))requestSteamTrophyArt(appId);
}
void Shell::openGameDataUtility() {
    const QString title=assets_.text("explore_category_game","msg_gamedata_utility",tr("Game Data Utility"));
    openHddPage(title,[root=assets_.hddRoot()](QString*){return gameDataRowsAt(root);},
                title,assets_.text("explore_category_game","msg_error_no_gamedata",tr("There is no game data.")));
}
// Whether Trophy Collection / Game Data Utility have anything to open, read once on a worker at start and after
// each content rescan, so pressing Cross on the row costs no disk access. XMB_DUMP_ENTRIES runs never probe, so
// scripted catalogue dumps keep the rows' unavailable path exactly as before; XMB_HDD_PAGES=1 lets a render-gate
// state that seeds its own synthetic dev_hdd0 (work/hdd-fixture.ts) open the pages anyway.
void Shell::probeHddContent() {
    if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES") && qEnvironmentVariable("XMB_HDD_PAGES")!=QLatin1String("1")){hddHasTrophies_=hddHasGameData_=false;return;}
    const quint64 request=++hddProbeRequest_;
    auto* watcher=new QFutureWatcher<QPair<bool,bool>>(this);
    connect(watcher,&QFutureWatcher<QPair<bool,bool>>::finished,this,[this,watcher,request]{
        const auto found=watcher->result();watcher->deleteLater();
        if(request!=hddProbeRequest_)return;
        hddHasTrophies_=found.first;hddHasGameData_=found.second;
    });
    watcher->setFuture(QtConcurrent::run([root=assets_.hddRoot(),steamRoot=steamRoot_,steamId=steamId_]{
        return qMakePair(hasTrophySets(root) || hasSteamAchievementSets(steamRoot,steamId),hasGameDataEntries(root));}));
    pollSteamTrophies();   // the account is known now: record the unlock baseline (or catch up after a rescan)
}
void Shell::stopPreviewAudio() {
    previewDebounce_.stop();
    if(!activePreviewPath_.isEmpty())activePreviewPath_.clear();
    if(previewPlayer_ && previewPlayer_->playbackState()!=QMediaPlayer::StoppedState) {
        previewPlayer_->stop();
        previewPlayer_->setSource({});
    }
}
void Shell::syncPreviewAudio() {
    const bool blocked=diagnostics::safeMode()
        || clockOverride_.isValid()
        || qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")
        || qEnvironmentVariable("XMB_PREVIEW_AUDIO")==QLatin1String("0")
        || preferences_.value("audio/muted").toBool()
        || preferences_.value("audio/volume").toInt()<=0
        || mediaOpen_ || inGame_ || gameRunning() || psMenu_ || optionsOpen_ || !message_.isEmpty() || busy() || loggedOut_;
    if(blocked){stopPreviewAudio();return;}
    const auto& rows=entries();
    if(rows.isEmpty()){stopPreviewAudio();return;}
    const int idx=std::clamp(selection(),0,int(rows.size())-1);
    const QString path=rows[idx].previewAudioPath;
    if(path.isEmpty()){stopPreviewAudio();return;}
    if(previewAudio_) {
        previewAudio_->setVolume(std::clamp(preferences_.value("audio/volume").toInt(),0,100)/100.f*0.65f);
        previewAudio_->setMuted(false);
    }
    if(path==activePreviewPath_ && (previewDebounce_.isActive() || (previewPlayer_ && previewPlayer_->playbackState()==QMediaPlayer::PlayingState)))
        return;
    stopPreviewAudio();
    activePreviewPath_=path;
    previewDebounce_.start();
}
// --- Network column from the firmware's XMBML -------------------------------------------------------
// audit/FIRMWARE-PARITY-GAPS.md row 8 (M1) and audit/XMBML-NETWORK.md: the 4.93 firmware describes this
// column in vsh/resource/explore/xmb/category_network.xml - the root view lists the rows as <Query>
// nodes in display order, and each query names a pixmap view whose <Table> carries title_rsc and
// icon_rsc. Those keys are resolved through the RCO's English strings. Read once per process, read-only,
// bounded by readXmbDocument and the row cap; the built-in list stays in place when the definition
// cannot be read, and the reason is logged.
void Shell::resolveNetworkColumn() {
    const auto category=std::find_if(categories_.begin(),categories_.end(),[](const Category& c){return c.id==QStringLiteral("network");});
    if(category==categories_.end())return;
    const QString container=QStringLiteral("explore_category_network");
    const bool verbose=qEnvironmentVariableIsSet("XMB_XMBML_LOG") && qEnvironmentVariable("XMB_XMBML_LOG")!=QStringLiteral("0");
    QElapsedTimer timer;timer.start();
    const auto column=readCategoryView(QDir(assets_.root()).filePath(QStringLiteral("vsh/resource/explore/xmb/category_network.xml")));
    const QString parseMs=QString::number(timer.nsecsElapsed()/1e6,'f',2);
    const auto builtin=[&](const QString& reason) {
        qWarning().noquote()<<"xmbml: network column keeps its built-in rows:"<<reason<<column.path
            <<("(definition parsed in "+parseMs+" ms)");
        for(auto& entry:category->entries)entry.source=QStringLiteral("fallback");
        if(verbose)for(const auto& entry:category->entries)
            qInfo().noquote()<<"xmbml: network fallback row"<<entry.id<<"("<<entry.title<<") source=fallback";
    };
    if(!column.ok()){builtin(column.error);return;}
    // Labels the firmware builds in a plugin rather than in XMBML: this file's seg_premo view is the bare
    // <Item class="type:x-xmb/xmlpremo">, and the 4.93 shop variant of the same column
    // (category_network_shop.xml, same dev_flash) carries the table this one omits (title_rsc
    // msg_psp_connection, icon_rsc tex_premo); explore_category_network ships both strings plus
    // msg_download_control/tex_dl_manage for the download query the ese plugin answers.
    struct PluginLabel { QString msg,texture; };
    static const QHash<QString,PluginLabel> pluginLabels{
        {"seg_premo",{"msg_psp_connection","tex_premo"}},
        {"seg_dlctrl",{"msg_download_control","tex_dl_manage"}}};
    // Last resort only, for a dev_flash whose RCO text is unreadable: the labels this build shipped
    // before the column came from XMBML.
    static const QHash<QString,QPair<QString,QString>> lastResort{
        {"seg_manual",{"Online Instruction Manuals","tex_onlinemanual"}},
        {"seg_premo",{"Remote Play","tex_premo"}},
        {"seg_browser",{"Internet Browser","tex_browser"}},
        {"seg_kensaku",{"Internet Search","tex_kensaku"}},
        {"seg_dlctrl",{"Download Management","tex_dl_manage"}}};
    // The XMBML item class decides the native action. Almost every Network row in 4.93 is a browser
    // handoff, a browser plugin action, Remote Play, an in-game row or a console-owned list; the one
    // exception is the download queue, which Steam keeps in a form this build can read. The XMBML
    // carries no URL, so an Action::OpenUrl target would have to be invented. The reason is logged per
    // row and recorded in the audit.
    const auto actionFor=[](RowKind kind,const XmbmlRow& row)->std::pair<Action,QString> {
        switch(kind) {
        case RowKind::DownloadControl:
            return {Action::SteamDownloads,QStringLiteral("the console's download plugin lists its queue; "
                "this build lists Steam's own download queue from the app manifests Steam writes")};
        case RowKind::WebBrowser:
            return {Action::Unavailable,QStringLiteral("the firmware hands this node to the PS3 Internet Browser; "
                "this build has no browser and the XMBML carries no URL to hand to the host one")};
        case RowKind::ModuleAction:
            return {Action::Unavailable,QStringLiteral("the plugin the firmware runs (")+(row.moduleName.isEmpty()?QStringLiteral("unknown"):row.moduleName)+
                QLatin1Char(':')+(row.moduleAction.isEmpty()?QStringLiteral("unknown"):row.moduleAction)+
                QStringLiteral(") is part of the PS3 browser, which this build does not have")};
        case RowKind::RemotePlay:
            return {Action::Unavailable,QStringLiteral("Remote Play needs a PS3 and a registered PSP/Vita; "
                "the PC equivalent is a different, destructive remote-desktop path")};
        case RowKind::DynamicProvider:
            return {Action::Unavailable,QStringLiteral("the row is produced by the console's ")+row.provider+
                QStringLiteral(":// provider at run time; this build has no such provider")};
        case RowKind::InGameExit:
        case RowKind::Unknown:
            break;
        }
        return {Action::Unavailable,QStringLiteral("the item class is not mapped to a native action")};
    };
    QVector<Entry> rows;
    int unresolved=0;
    for(const auto& row:column.rows) {
        // Firmware visibility that this build cannot reach: the in-game XMB, and the installed-content
        // query (addInstalledApps() appends those rows at the gameDir position, after the page rows).
        if(row.inGameOnly) {
            if(verbose)qInfo().noquote()<<"xmbml: network skip"<<row.key<<"(in-game only: this build has no in-game XMB)";
            continue;
        }
        if(row.key==QStringLiteral("gameDir")) {
            if(verbose)qInfo().noquote()<<"xmbml: network skip gameDir (the installed-content scan owns these rows)";
            continue;
        }
        QString title,source;
        if(!row.titleRsc.isEmpty()) {
            title=assets_.text(container,row.titleRsc);
            if(!title.isEmpty())source=QStringLiteral("xmbml");
        }
        if(title.isEmpty() && pluginLabels.contains(row.key)) {
            title=assets_.text(container,pluginLabels[row.key].msg);
            if(!title.isEmpty())source=QStringLiteral("rco");
        }
        if(title.isEmpty()) {
            title=lastResort.value(row.key).first;
            if(!title.isEmpty())source=QStringLiteral("builtin");
        }
        if(title.isEmpty()){++unresolved;qWarning().noquote()<<"xmbml: network row"<<row.key<<"has no title (no title_rsc, no plugin label)";continue;}
        QString texture=row.iconRsc;
        if(texture.isEmpty())texture=pluginLabels.value(row.key).texture;
        if(texture.isEmpty())texture=lastResort.value(row.key).second;
        Entry entry=item(row.id,title,texture,container,Action::Unavailable);
        entry.source=source;
        if(!row.infoRsc.isEmpty())entry.detail=assets_.text(container,row.infoRsc);
        // The Remote Play row is the bare plugin item (no info_rsc in the XMBML); the console shows explore_category_network's
        // msg_remoteplay_explanation under it when focused (RPCS3 4.93, parity sweep 8).
        else if(row.key==QLatin1String("seg_premo") || row.id==QLatin1String("premo"))entry.detail=assets_.text(container,"msg_remoteplay_explanation");
        const auto decision=actionFor(row.kind(),row);
        entry.action=decision.first;
        if(verbose)qInfo().noquote()<<"xmbml: network row"<<entry.id<<"key="+row.key
            <<"class="+(row.itemClass.isEmpty()?QStringLiteral("-"):row.itemClass)
            <<"title=\""+entry.title+"\""<<"titleSource="+(row.titleRsc.isEmpty()?source:row.titleRsc)
            <<"texture="+entry.texture<<"action="+QString::number(int(entry.action))<<"source="+source
            <<"reason=\""+decision.second+"\"";
        rows.push_back(std::move(entry));
    }
    if(rows.isEmpty()){builtin(QStringLiteral("no row of the definition could be titled")+" ("+QString::number(unresolved)+QStringLiteral(" unresolved)"));return;}
    category->entries=rows;
    qInfo().noquote()<<QStringLiteral("xmbml: network column resolved %1 rows from category_network.xml "
        "(queries %2, sha256 %3): parsed in %4 ms, resolved in %5 ms%6")
        .arg(int(rows.size())).arg(column.queries).arg(column.sha256.left(12)).arg(parseMs)
        .arg(QString::number(timer.nsecsElapsed()/1e6,'f',2))
        .arg(unresolved?QStringLiteral(", %1 untitleable rows").arg(unresolved):QString());
}
// --- The three media columns, from the firmware's XMBML ---------------------------------------------
// audit/FIDELITY-MEDIA.md V1/M1/P1 (and audit/MENUS-XMBML.md's column mechanism): category_video.xml,
// category_music.xml and category_photo.xml describe each media column as the root view's ordered <Query>
// list, and each query names the pixmap view whose <Table> carries the row's title_rsc and icon_rsc. The
// Network column proved this reader (resolveNetworkColumn above); the media columns are the same mechanism
// with one difference the console frames decide: a column at rest shows only the rows the console always
// registers - the utility rows - because every other query is a provider (an inserted disc, a DLNA server,
// the HDD contents, an install in progress) that has nothing to list on this rig and needs no row.
//   Video  3 rows: BD Data Utility, Search for Media Servers, Video Editor & Uploader  (col2-video-r00..r02)
//   Music  2 rows: Search for Media Servers, Playlists                                (col-music-r00/r01)
//   Photo  3 rows: Search for Media Servers, Photo Gallery, Playlists                 (col-photo-r00..r02)
// The rows this build adds for its own features (the library folder, the folder picker, Photo Settings)
// follow the console's rows in that order and carry source = "native", so a dump separates the two sets
// without a second list. A definition that cannot be read keeps the built-in table in the constructor,
// which is written in the same order, and says so.
void Shell::resolveMediaColumns() {
    struct Spec {
        const char* id;         // the native row id (what the catalogue and the activation path know)
        Action action;          // what Cross does; Unavailable carries `why` on its page
        const char* titleRsc;   // the column RCO's own key, used when the definition's view has none
        const char* icon;       // the texture, used when the definition's view has none
        const char* container;  // the RCO the icon is read from
        const char* why;        // the reason Cross cannot perform the firmware's action
    };
    static const QHash<QString,Spec> specs{
        // Video (category_video.xml root view, in document order)
        {"video:seg_bddata_mgmt",{"bddata",Action::Unavailable,"msg_bd_data_utility","item_tex_plain_folder","explore_category_video",
            "BD Data Management lists the bonus data a Blu-ray disc wrote to the console's hard disk. This computer has "
            "no Blu-ray drive and no PS3 BD data store, so there is nothing to manage."}},
        {"video:seg_dlna_scan",{"dlna-scan",Action::DlnaScan,"msg_scan_mediaserver","item_tex_dlna_scan","explore_category_video",
            "Looks for DLNA media servers on your network and lists what they share."}},
        {"video:seg_editingvideo_mgmt",{"video-editor",Action::Unavailable,"msg_video_editor_and_upload","item_tex_upload","explore_category_video",
            "The PS3's video editor works on clips recorded on the console. This computer has no capture device and "
            "no editor, so there is nothing to open."}},
        // Music (category_music.xml)
        {"music:seg_dlna_scan",{"dlna-scan",Action::DlnaScan,"msg_scan_mediaserver","item_tex_dlna_scan","explore_category_music",
            "Looks for DLNA media servers on your network and lists what they share."}},
        {"music:seg_playlist_mgmt",{"playlists",Action::PlaylistFolder,"msg_playlists","tex_playlist","explore_category_music",""}},
        // Photo (category_photo.xml)
        {"photo:seg_dlna_scan",{"dlna-scan",Action::DlnaScan,"msg_scan_mediaserver","item_tex_dlna_scan","explore_category_photo",
            "Looks for DLNA media servers on your network and lists what they share."}},
        // Photo Gallery (hakoniwa, hknw_plugin): the library area is recreated in gallery_*.cpp (audit/PHOTO-GALLERY.md);
        // the Playlist and Network areas, the 15 package floors and the face groupings are not.
        {"photo:seg_hakoniwa",{"gallery",Action::PhotoGallery,"msg_photo_gallery","","file",""}},
        {"photo:seg_playlist_mgmt",{"playlists",Action::PlaylistFolder,"msg_playlists","tex_playlist","explore_category_photo",""}}};
    // The queries a media column never draws at rest, each with the reason it is not a row here. A provider with
    // nothing attached produces no row on the console either, which is why these are skipped rather than listed.
    static const QHash<QString,QString> skipped{
        {"video:seg_welcome","the PlayStation Store video page: this build has no store session"},
        {"video:seg_gameexit","the in-game Quit Game row: inserted only while a launched title runs (ingame:quit)"},
        {"video:gameDir","the installed-content scan owns these rows (this build lists none for Video)"},
        {"video:seg_dlna_device","a discovered DLNA server: this build lists servers on the Search for Media Servers page, not at the root"},
        {"video:seg_bdmav_device","an inserted Blu-ray disc: no drive"},
        {"video:seg_avchd_device","an inserted AVCHD disc: no drive"},
        {"video:seg_dvdv_device","an inserted DVD: no drive"},
        {"video:seg_data_device","a data disc: no drive"},
        {"video:seg_hdd_install","an install in progress: the console's own download queue"},
        {"video:seg_hdd_contents","the HDD's video contents: Video Library is this build's version of it"},
        {"music:seg_now","the now-playing provider: this build opens the playback page from the playing track instead of a root row"},
        {"music:seg_welcome","the PlayStation Store music page: this build has no store session"},
        {"music:seg_gameexit","the in-game Quit Game row: inserted only while a launched title runs (ingame:quit)"},
        {"music:gameDir","the installed-content scan owns these rows (this build lists none for Music)"},
        {"music:seg_dlna_device","a discovered DLNA server: this build lists servers on the Search for Media Servers page, not at the root"},
        {"music:seg_sacd_device","an inserted SA-CD: no drive"},
        {"music:seg_cdda_device","an inserted audio CD: no drive"},
        {"music:seg_dsd_device","an inserted DSD disc: no drive"},
        {"music:seg_data_device","a data disc: no drive"},
        {"music:seg_hdd_contents","the HDD's music contents: Music Library is this build's version of it"},
        {"photo:seg_screenshot","the screenshot list: a console capture store this build does not keep"},
        {"photo:seg_gameexit","the in-game Quit Game row: inserted only while a launched title runs (ingame:quit)"},
        {"photo:gameDir","the installed-content scan owns these rows (this build lists none for Photo)"},
        {"photo:seg_dlna_device","a discovered DLNA server: this build lists servers on the Search for Media Servers page, not at the root"},
        {"photo:seg_data_device","a data disc: no drive"},
        {"photo:seg_hdd_contents","the HDD's photo contents: Photo Library is this build's version of it"}};
    // The native rows each column appends, by the ids the built-in table already declared. They are taken
    // from the current entries so their action/value/setting stay exactly as the table wrote them.
    static const QHash<QString,QStringList> nativeIds{
        {"video",{"continue","library"}},{"music",{"library","spotify"}},
        {"photo",{"library","options"}}};
    static const QHash<QString,QString> xmlFiles{
        {"video","category_video.xml"},{"music","category_music.xml"},{"photo","category_photo.xml"}};
    const bool verbose=qEnvironmentVariableIsSet("XMB_XMBML_LOG") && qEnvironmentVariable("XMB_XMBML_LOG")!=QStringLiteral("0");
    for(auto& category:categories_) {
        const auto& file=xmlFiles.value(category.id);
        if(file.isEmpty())continue;
        const auto container=xmlFiles.contains(category.id)?QStringLiteral("explore_category_")+category.id:QString();
        QVector<Entry> native;
        for(const auto& entry:category.entries)if(nativeIds.value(category.id).contains(entry.id))native.push_back(entry);
        if(native.isEmpty())continue;
        QElapsedTimer timer;timer.start();
        const auto column=readCategoryView(QDir(assets_.root()).filePath(QStringLiteral("vsh/resource/explore/xmb/")+file));
        const auto builtin=[&](const QString& reason) {
            for(auto& entry:category.entries)
                entry.source=nativeIds.value(category.id).contains(entry.id)?QStringLiteral("native"):QStringLiteral("fallback");
            qWarning().noquote()<<"xmbml:"<<category.id<<"column keeps its built-in rows:"<<reason<<column.path;
        };
        if(!column.ok()){builtin(column.error);continue;}
        QVector<Entry> rows;
        int skippedRows=0,nativeRows=0;
        for(const auto& row:column.rows) {
            const QString key=category.id+QLatin1Char(':')+row.key;
            const auto spec=specs.constFind(key);
            if(spec==specs.cend()) {
                ++skippedRows;
                if(verbose)qInfo().noquote()<<"xmbml:"<<category.id<<"skip"<<row.key
                    <<"("+skipped.value(key,QStringLiteral("no row of this build's definition names it"))+")";
                continue;
            }
            QString title;
            if(!row.titleRsc.isEmpty())title=assets_.text(container,row.titleRsc);
            if(title.isEmpty())title=assets_.text(container,QString::fromLatin1(spec->titleRsc));
            if(title.isEmpty()){++skippedRows;qWarning().noquote()<<"xmbml:"<<category.id<<"row"<<row.key<<"has no title";continue;}
            QString texture=row.iconRsc;
            QString iconContainer=container;
            if(texture.isEmpty()) {
                texture=QString::fromLatin1(spec->icon);
                iconContainer=QString::fromLatin1(spec->container);
            }
            Entry entry=item(QString::fromLatin1(spec->id),title,texture,iconContainer,spec->action);
            entry.detail=QString::fromLatin1(spec->why);
            // Photo Gallery's art is the firmware's own hakoniwa.png on dev_flash, not an RCO texture; it is
            // square (180x180) where an installed title's ICON0 is a wide card, so the row says so and the view
            // keeps it in the icon box (Entry::iconSized).
            if(texture.isEmpty() && iconContainer==QLatin1String("file")) {
                entry.texture=QDir(assets_.root()).filePath(QStringLiteral("vsh/resource/explore/icon/hakoniwa.png"));
                entry.iconSized=true;
            }
            entry.source=row.titleRsc.isEmpty()?QStringLiteral("xmbml+plugin"):QStringLiteral("xmbml");
            // The Settings column's icon override map and the theme's entry icons key off these ids, so a
            // resolved media row keeps the container the definition gave it.
            if(verbose)qInfo().noquote()<<"xmbml:"<<category.id<<"row"<<entry.id<<"key="+row.key
                <<"view="+(row.viewId.isEmpty()?QStringLiteral("-"):row.viewId)
                <<"title=\""+entry.title+"\""<<"titleRsc="+(row.titleRsc.isEmpty()?QString::fromLatin1(spec->titleRsc):row.titleRsc)
                <<"texture="+entry.texture<<"container="+iconContainer
                <<"action="+QString::number(int(entry.action))<<"source="+entry.source;
            rows.push_back(std::move(entry));
        }
        for(auto& entry:native){entry.source=QStringLiteral("native");rows.push_back(entry);++nativeRows;}
        if(rows.size()==native.size()){builtin(QStringLiteral("no row of the definition is a row of this column"));continue;}
        category.entries=rows;
        qInfo().noquote()<<QStringLiteral("xmbml: %1 column resolved %2 rows from %3 (queries %4, sha256 %5): "
            "%6 from the definition, %7 native, %8 queries skipped, parsed in %9 ms")
            .arg(category.id).arg(int(rows.size())).arg(file).arg(column.queries).arg(column.sha256.left(12))
            .arg(int(rows.size())-nativeRows).arg(nativeRows).arg(skippedRows)
            .arg(QString::number(timer.nsecsElapsed()/1e6,'f',2));
    }
}
// Launches a child and keeps it parented so the XMB knows when it returns. While it runs the
// idle auto-close is suppressed; on exit the library is rescanned and the column restored,
// which is the return lifecycle a launched game needs (audit/FEATURE-COVERAGE.md, ISC-20).
bool Shell::startTracked(const QString& program,const QStringList& arguments,const QString& workingDirectory,const QString& title,const DisplaySpec& displaySpec,
        std::function<bool(const std::function<void(const QString&)>&)> successor) {
    stopPreviewAudio();
    if(!game_.isNull()){showMessage(QObject::tr("A title is already running."),MessageKind::Page);return false;}
    // A Linux .desktop entry runs its Exec= command and an AppImage gets its execute bit (desktop_entry.h, issue #10).
    const auto target=desktopentry::resolve(program,arguments,workingDirectory);
    if(!target.error.isEmpty()) {
        showErrorPage(title,QObject::tr("This title could not be started.")+QLatin1Char(' ')+target.error,
            {QObject::tr("Check that the application is still installed, then try again.")});
        emit changed();
        return false;
    }
    // D9: the title's own resolution / refresh / HDR, applied before it starts and put back exactly when it ends however it
    // ends (the restore state is on disk before the first change; audit/DISPLAY-MODES.md). An unsupported request is logged
    // and skipped by the controller, never forced.
    auto* displayController=displaySpec.present?display::activeController():nullptr;
    const bool displayChanged=displayController && displayController->apply(displaySpec,title);
    const auto restoreDisplay=[displayController,displayChanged](const QString& why){if(displayChanged)displayController->restore(why);};
    auto* process=new QProcess(this);
    process->setProgram(target.program);
    process->setArguments(target.arguments);
    if(!target.workingDirectory.isEmpty())process->setWorkingDirectory(target.workingDirectory);
    process->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(process,&QProcess::errorOccurred,this,[this,process,title,restoreDisplay](QProcess::ProcessError error){
        if(error!=QProcess::FailedToStart)return;
        restoreDisplay(QStringLiteral("title failed to start"));
        const QString cause=QObject::tr("This title could not be started.")+
            (process->errorString().isEmpty()?QString{}:QStringLiteral(" (")+process->errorString()+QStringLiteral(")"));
        process->deleteLater();game_.clear();
        // The firmware's error-code page (D2, spec-only) is the surface for a start failure: a title, a
        // Possible Cause and Suggested Actions. The cause here is the OS's own report and the action is
        // this build's wording - the firmware's own action bullets are network/PSN-specific.
        showErrorPage(title,
            cause,{QObject::tr("Check that the application is still installed, then try again.")});
        emit changed();
    });
    connect(process,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,
            [this,process,title,restoreDisplay,successor](int code,QProcess::ExitStatus status){
        // A launcher that hands over to a successor browser process and exits (P6/ZF6): keep the title running on the successor.
        if(successor && status==QProcess::NormalExit && successor(restoreDisplay)){process->deleteLater();game_.clear();return;}
        if(launchCover_)launchCover_->titleEnded(status==QProcess::CrashExit?QStringLiteral("crashed, exit %1").arg(code):QStringLiteral("exit %1").arg(code));
        process->deleteLater();game_.clear();gameTitle_.clear();gameIsRpcs3_=false;touch();
        restoreDisplay(status==QProcess::CrashExit?QStringLiteral("title crashed"):QStringLiteral("title ended"));
        qInfo().noquote()<<"returned from"<<title<<"exit"<<code<<(status==QProcess::NormalExit?"normal":"crashed");
        clearInGame();
        if(quitStage_>0) {
            // Quit Game asked for this end: report which stage got the process out (audit/INGAME-XMB-DESIGN step 3).
            static const char* const stages[]={"none","cooperative (WM_CLOSE)","terminate","kill"};
            qInfo().noquote()<<"ingame: quit ended by stage"<<stages[std::clamp(quitStage_,0,3)]<<"title="+quitTitle_;
            quitStage_=0;quitTitle_.clear();
            // The pre-quit Yes/No box is the only confirmation; return to the XMB silently.
            emit changed();
            refreshContent();
            return;
        }
        // A normal title exit returns silently; keep the diagnostic surface for an unexpected crash.
        if(status==QProcess::CrashExit) {
            showMessage(title,QObject::tr("This title ended unexpectedly."),MessageKind::Page);
            notify(title,QObject::tr("This title ended unexpectedly."),"tex_notification_caution");
        }
        emit changed();
        refreshContent();
    });
    process->start();
    if(!process->waitForStarted(4000)){
        restoreDisplay(QStringLiteral("title did not start"));
        const QString cause=QObject::tr("This title could not be started.")+
            (process->errorString().isEmpty()?QString{}:QStringLiteral(" (")+process->errorString()+QStringLiteral(")"));
        process->deleteLater();
        showErrorPage(title,cause,{QObject::tr("Check that the application is still installed, then try again.")});
        return false;
    }
    game_=QPointer<QProcess>(process);
    gameTitle_=title;
    gameCategory_=categories_.value(category_).id;
    activity_.start();
    qInfo().noquote()<<"launch:"<<target.program<<target.arguments.join(' ')<<"(tracked)"<<(target.program==program?QString():QStringLiteral("from ")+program);
    emit changed();
    return true;
}
bool Shell::launchWebApp(const Entry& entry) {
    if(!entry.id.startsWith(QLatin1String("custom:")))return false;
    const QString id=entry.id.mid(7);
    const auto app=std::find_if(contentApps_.cbegin(),contentApps_.cend(),[&](const auto& a){return a.id==id && a.kind==QLatin1String("web");});
    if(app==contentApps_.cend())return false;
    const QString window=webLaunch::normalizeWindow(app->window);
    if(window.isEmpty()||window==QLatin1String("browser")){qInfo().noquote()<<"web: "+app->id<<"window=browser, system default browser";return false;}
    const QString exe=webLaunch::findChromium();
    if(exe.isEmpty()){qInfo().noquote()<<"web: "+app->id<<"no Chromium browser found, falling back to the system default browser";return false;}
    const QString profile=QDir(dataDirectory_).filePath("browser-profile");
    QDir().mkpath(profile);
    if(gameRunning()){showMessage(QObject::tr("A title is already running."),MessageKind::Page);return true;}
    // Stale profile (P6 leftover): an earlier XMB run that was killed may have left a browser on this profile. A second
    // process would only forward to it and exit, so the old one is adopted instead.
    int unreadable=0;
    const auto holders=webAdopt::findHolders(profile,&unreadable);
    if(unreadable>0)qInfo().noquote()<<"web: "+app->id<<unreadable<<"browser process(es) with an unreadable command line left alone";
    if(!holders.isEmpty())return adoptWebApp(entry,*app,exe,window,profile,holders.first().pid);
    qInfo().noquote()<<"web: "+app->id<<"window="+window<<"browser="+exe<<"profile="+profile;
    // Edge relaunches itself (--edge-skip-compat-layer-relaunch): the process started here can exit at once with code 0 while a
    // successor carries on on the same profile. When that happens inside 10 s the successor is adopted instead of reporting a return.
    const QString appId=app->id;
    auto started=std::make_shared<QElapsedTimer>();started->start();
    startTracked(exe,webLaunch::arguments(exe,app->url,window,profile),QString(),entry.title,app->display,
        [this,appId,title=entry.title,profile,started](const std::function<void(const QString&)>& restoreDisplay){
            if(started->elapsed()>10000)return false;
            const auto successors=webAdopt::findHolders(profile);
            if(successors.isEmpty())return false;
            const quint32 pid=successors.first().pid;
            if(!trackAdopted(appId,title,pid))return false;
            adoptedRestoreDisplay_=restoreDisplay;
            qInfo().noquote()<<"web: "+appId<<"the started process handed over after"<<started->elapsed()<<"ms; tracking its successor pid="+QString::number(pid);
            emit changed();
            return true;
        });
    return true;
}
// Adopts the browser an earlier run left on <data>/browser-profile (it names our profile in its own command line; see
// webAdopt::findHolders). No second browser is started for it: the chosen app's URL is handed to that browser by running the
// same executable with the same --user-data-dir (Chromium forwards the command line to the process that owns the profile and
// the forwarder exits), the old process is tracked as the running title, and its window is raised.
bool Shell::trackAdopted(const QString& id,const QString& title,quint32 pid) {
    adoptedHandle_=webAdopt::openWatch(pid);
    if(!adoptedHandle_){qWarning().noquote()<<"web: "+id<<"browser pid"<<pid<<"cannot be watched; not adopting";return false;}
    adoptedPid_=pid;adoptedSeenWindow_=false;adoptedNoWindow_=0;adoptedAge_.start();
    gameTitle_=title;
    gameCategory_=categories_.value(category_).id;
    gameIsRpcs3_=false;
    activity_.start();
    adoptedWatch_.start();
    return true;
}
bool Shell::adoptWebApp(const Entry& entry,const ContentApp& app,const QString& exe,const QString& window,const QString& profile,quint32 holderPid) {
    if(!trackAdopted(app.id,entry.title,holderPid))return false;
    adoptedRestoreDisplay_={};
    qInfo().noquote()<<"web: "+app.id<<"adopting stale browser pid="+QString::number(holderPid)<<"which holds"<<profile;
    webAdopt::allowForeground(holderPid);
    const QStringList args=webLaunch::arguments(exe,app.url,window,profile);
    const bool forwarded=QProcess::startDetached(exe,args);
    qInfo().noquote()<<"launch:"<<exe<<args.join(' ')<<(forwarded?"(forwarded to the adopted browser)":"(forwarding FAILED; adopted without navigating)")
        <<"(tracked pid="+QString::number(holderPid)+")";
    for(const int delay:{500,1000,1500,2500,4000})QTimer::singleShot(delay,this,[this,holderPid]{
        if(adoptedPid_!=holderPid || webAdopt::foregroundInTree(holderPid))return;
        const bool front=webAdopt::bringTreeForward(holderPid);
        qInfo().noquote()<<"web: adopted window raised="+QString::number(front?1:0)<<"pid="+QString::number(holderPid);
    });
    emit changed();
    return true;
}
void Shell::pollAdopted() {
    if(!adoptedPid_){adoptedWatch_.stop();return;}
    if(webAdopt::watchExited(adoptedHandle_)){finishAdopted(QStringLiteral("process exited"));return;}
    // The adopted browser may own other windows (the stale app window plus the one just forwarded), so the root can outlive the
    // window the user closed. Once windows have been seen, an empty tree for ~1 s means the user is done with it.
    if(webAdopt::treeHasVisibleWindow(adoptedPid_)){adoptedSeenWindow_=true;adoptedNoWindow_=0;return;}
    if((adoptedSeenWindow_ || adoptedAge_.elapsed()>8000) && ++adoptedNoWindow_>=4)finishAdopted(QStringLiteral("no window left"));
}
void Shell::finishAdopted(const QString& why) {
    const QString title=gameTitle_;
    adoptedWatch_.stop();
    webAdopt::closeWatch(adoptedHandle_);adoptedHandle_=nullptr;
    const quint32 pid=adoptedPid_;adoptedPid_=0;
    if(adoptedRestoreDisplay_){adoptedRestoreDisplay_(QStringLiteral("title ended"));adoptedRestoreDisplay_={};}
    gameTitle_.clear();gameIsRpcs3_=false;touch();
    qInfo().noquote()<<"returned from"<<title<<"(adopted browser pid="+QString::number(pid)+": "+why+")";
    clearInGame();
    if(quitStage_>0) {
        static const char* const stages[]={"none","cooperative (WM_CLOSE)","terminate","kill"};
        qInfo().noquote()<<"ingame: quit ended by stage"<<stages[std::clamp(quitStage_,0,3)]<<"title="+quitTitle_;
        quitStage_=0;quitTitle_.clear();
    }
    emit changed();
    refreshContent();
}
bool Shell::gameRunning() const {
    // Also true while a Steam handoff is being watched, so the idle auto-close cannot quit behind a game.
    return (!game_.isNull() && game_->state()!=QProcess::NotRunning) || adoptedPid_ || !steamGameId_.isEmpty();
}
bool Shell::titleRunning() const {
    // A pending Steam handoff still inhibits idle shutdown / another launch, but is not a game to overlay.
    return (!game_.isNull() && game_->state()==QProcess::Running) || adoptedPid_ ||
        (!steamGameId_.isEmpty() && steamTrack_.seenRunning && steamTrack_.consecutiveStopped==0);
}
// Linux: the running client is not observable (no registry), so the only supported hand-off is the
// steam:// URI. The XMB asks the OS to open it and makes no claim about whether the title started or
// exited; there is no lifecycle watch. XMB_STEAM_HANDOFF_CAPTURE (a file path) records the URI instead
// of opening it, so a scripted or smoke run can verify the exact hand-off without touching the desktop.
bool Shell::startSteamUriHandoff(const QString& appId,const QString& title) {
    const QString launchArgs=steamOverlay_.launchOptions.value(appId).trimmed();
    const QString uri=steamLaunchUriWithArgs(appId,launchArgs);
    if(uri.isEmpty()){showMessage(title,tr("This is not a Steam app."),MessageKind::Page);return false;}
    const QString capture=qEnvironmentVariable("XMB_STEAM_HANDOFF_CAPTURE").trimmed();
    if(!capture.isEmpty()) {
        QFile file(capture);
        if(!file.open(QIODevice::WriteOnly|QIODevice::Append)) {
            qWarning().noquote()<<"steam: hand-off capture could not be opened:"<<capture;
            showMessage(title,tr("Steam could not be opened."),MessageKind::Page);
            return false;
        }
        file.write((uri+QLatin1Char('\n')).toUtf8());
        qInfo().noquote()<<"steam: hand-off (captured)"<<uri<<"for"<<title;
        return true;
    }
    qInfo().noquote()<<"steam: hand-off"<<uri<<"for"<<title;
    if(QDesktopServices::openUrl(QUrl(uri))){interactionAudio_.play(InteractionAudio::Cue::Confirm);return true;}
    showMessage(title,tr("Steam could not be opened."),MessageKind::Page);
    return false;
}
// A non-Steam shortcut is tracked by its 64-bit game id (steam_shortcuts.h); the registry flag, when Steam keeps one for
// it, lives under the 32-bit shortcut id (audit/STEAM-SHORTCUTS.md, not verified on a real client).
static const SteamShortcut* steamShortcutByGameId(const QVector<SteamShortcut>& list,const QString& gameId) {
    for(const auto& s:list)if(s.gameId()==gameId)return &s;
    return nullptr;
}
static QString steamStateKey(const QString& gameId) {
    const QString registryId=steamShortcutRegistryAppId(gameId);
    return registryId.isEmpty()?gameId:registryId;
}
// Steam launches itself, so the only honest lifecycle signal is Steam's own registry state. The
// handoff records the app id, watches Apps\<id>\Running, and reports the return when it clears.
bool Shell::startSteamTracked(const QString& appId,const QString& title) {
    stopPreviewAudio();
#ifndef Q_OS_WIN
    // No registry observation on Linux: hand the steam:// URI to the OS and stop, claiming nothing
    // about launch or exit. The Windows lifecycle path below is the only one that watches state.
    return startSteamUriHandoff(appId,title);
#else
    // Steam background mode: the client must be up (hidden) before it is asked to launch anything. When it already is,
    // the launch runs at once; otherwise the XMB starts it, shows what it is waiting for, and launches when it is ready.
    if(steamLaunchPending_){qInfo().noquote()<<"steam hide: a launch is already waiting for the Steam client; ignored"<<title;return true;}
    // A title Steam reports as needing an update does not start: the console asked "The system software ... you must
    // update to ... Do you want to update now?" before it would run a disc. The same box here, answered from the pad;
    // Yes hands the update to Steam's queue (Download Management shows it) and the owner starts the game afterwards.
    // Without it Steam raises its own update window for the owner, who may have no keyboard or mouse.
    if(!steamFake() && !isSteamShortcutGameId(appId) && steamTitleView(appId).state==SteamTitleState::UpdateAvailable) {
        qInfo().noquote()<<"launch: update required for"<<title<<"- asking before Steam is started";
        // The console has no launch-time patch question of its own (a game asks through the system dialog), so the box is
        // built from firmware lines: game_ext_plugin's "The latest update data has been found." and npsignin_plugin's
        // "Do you want to update now?".
        const QString found=assets_.text("game_ext_plugin","msg_update_found_from_xmb",
            tr("The latest update data has been found.")).section(QLatin1Char(0x0A),0,0);
        const QString ask=assets_.text("npsignin_plugin","msg_update_need_update_update_ask",
            tr("A system software update is required.")+QLatin1Char(0x0A)+tr("Do you want to update now?")).section(QLatin1Char(0x0A),-1);
        showConfirm(title,found+QLatin1Char(0x0A)+ask,
                    [this,appId,title]{
                        startSteamClientDownload(appId,title,false);
                        // The console showed the install's progress right away. A full-screen page that blocks the pad is
                        // wrong for a transfer that can run for hours, so show Download Management once Steam has queued
                        // it (the page lists the progress and Circle leaves it); only from the root, never over a page.
                        QTimer::singleShot(4500,this,[this]{if(pages_.isEmpty() && !titleRunning() && messageKind_==MessageKind::None)openSteamDownloads();});
                    });
        return true;
    }
    steamLaunchPending_=true;
    ensureSteamClient(title,[this,appId,title]{steamLaunchPending_=false;startSteamNow(appId,title);});
    return true;
#endif
}
// Steam's health (steam_health.h) from the cheap read-only facts: steam.exe present, the registered client process alive,
// the account it reports, and whether the XMB's own client start is still waiting. Offline mode has no verified source
// yet, so it is passed as unknown and never reported.
SteamHealth Shell::steamHealthNow() const {
    SteamHealthFacts facts;
    facts.exeFound=!steamRoot_.isEmpty() && QFileInfo(QDir(steamRoot_).filePath("steam.exe")).isFile();
    facts.startInProgress=steamStarter_.running();
#ifdef Q_OS_WIN
    const auto client=steamhide::readClientState(steamRegistryKeyPath());
    facts.clientAlive=client.alive;
    facts.activeUser=client.alive?client.activeUser:0;
#endif
    return steamHealth(facts);
}
bool Shell::startSteamNow(const QString& appId,const QString& title) {
#ifdef Q_OS_WIN
    // R-A4: a launch is refused while Steam is signed in as another account than the library on screen (a switch is in
    // flight or was made in Steam): the title may not belong to that account. Only an observed difference blocks it.
    if(!steamFake() && steamAccountGuard(steamId_,steamActiveAccountFromRegistry(steamRoot_))==SteamAccountGuard::DifferentAccount) {
        qWarning().noquote()<<"launch: refused for"<<title<<"- Steam is signed in as a different account than the library on screen";
        showMessage(title,steamAccountGuardText(),MessageKind::Page);
        return false;
    }
#endif
    // Behind the launch cover: Steam may start a launcher, apply an update or switch modes before the game shows.
    coverLaunch(title,true,[this,appId,title]{return launchSteamApp(appId,title);});
    return true;
}
bool Shell::launchSteamApp(const QString& appId,const QString& title) {
    QString exe=QDir(steamRoot_).filePath("steam.exe");
    QStringList launchArguments{"-applaunch",appId};
    const bool shortcut=isSteamShortcutGameId(appId);
    // A non-Steam shortcut goes through Steam by its shortcut game id; its own launch options live in shortcuts.vdf and
    // Steam applies them. The exact form is to be verified on the real HTPC (audit/STEAM-SHORTCUTS.md).
    if(shortcut)launchArguments={steamShortcutLaunchUri(appId)};
    const QString extraArgs=shortcut?QString():steamOverlay_.launchOptions.value(appId).trimmed();
    if(!extraArgs.isEmpty())launchArguments<<QProcess::splitCommand(extraArgs);
    QString launchDirectory=steamRoot_;
    if(steamFake()) {
        // Test seam: start the stand-in game from the scratch library's install folder, never steam.exe.
        QString dir;for(const auto& g:steamInstalled_.games)if(g.appId==appId){dir=g.installDirectory;break;}
        const QString name=qEnvironmentVariable("XMB_STEAM_FAKE_EXE");
        exe=dir.isEmpty()||name.isEmpty()?QString():QDir(dir).filePath(name);
        launchArguments=qEnvironmentVariable("XMB_STEAM_FAKE_ARGS").split(' ',Qt::SkipEmptyParts);
        launchDirectory=dir;
    }
    // Controller mode: the virtual pad is created BEFORE the game starts (games enumerate pads at start-up); a failed create
    // only changes the row's status, the launch goes ahead either way, and a launch that fails removes the pad again.
    const bool started=controllerLaunch(appId,[&]{return QFileInfo(exe).isFile() && QProcess::startDetached(exe,launchArguments,launchDirectory);});
    if(!started) {
        showMessage(title,steamStartFailureText(QFileInfo(exe).isFile(),steamHealthNow()),MessageKind::Page);
        return false;
    }
    steamGameId_=appId;gameTitle_=title;gameCategory_=QStringLiteral("game");gameIsRpcs3_=false;steamTrack_={};
    steamWatchAge_.start();steamWatch_.start();
    gameActivation_=launchplan::Activation();gameActivationPid_=0;gameActivationTimer_.stop();
    activity_.start();
    steamStallBegin(appId);
    launchTimelineMark(launchplan::Timeline::Event::LaunchCommand);
    qInfo().noquote()<<"launch: steam"<<launchArguments.join(' ')<<(shortcut?"(non-Steam shortcut; watched through Steam's registry and the shortcut's own process)":"(watched through Steam's registry)");
    armSteamSweep(120000);   // keeps a Steam window (Big Picture, News, an update dialog) off the screen while the title starts
    emit changed();
    return true;
}
// ---- Steam background mode (steam_hidden.h, audit/STEAM-HIDDEN.md) -------------------------------------------
bool Shell::steamHideActive(QString* why) const {
    const auto no=[&](const QString& reason){if(why)*why=reason;return false;};
    if(steamhide::killSwitchEngaged())return no(QStringLiteral("XMB_STEAM_HIDE=0"));
    if(!preferences_.value("steam/background").toBool())return no(QStringLiteral("Steam Background Mode is off"));
    if(steamFake())return no(QStringLiteral("XMB_STEAM_FAKE test seam"));
    if(steamRoot_.isEmpty() || !QFileInfo(QDir(steamRoot_).filePath("steam.exe")).isFile())return no(QStringLiteral("Steam is not installed"));
    if(steamhide::processIsElevated())return no(QStringLiteral("the XMB runs as administrator and Steam would inherit that"));
    return true;
}
void Shell::steamStartShow(const QString& text) {
    if(steamStartTitle_.isEmpty()) {
        steamStartStatus_=text;status_=text;
    } else {
        showMessage(steamStartTitle_,text,MessageKind::Page);
        steamStartText_=message_;
    }
    qInfo().noquote()<<"steam hide: status:"<<text;
    emit changed();
}
void Shell::steamStartClear() {
    if(!steamStartText_.isEmpty() && message_==steamStartText_)clearMessage();
    steamStartText_.clear();
    if(!steamStartStatus_.isEmpty() && status_==steamStartStatus_)status_.clear();
    steamStartStatus_.clear();
}
void Shell::ensureSteamClient(const QString& title,std::function<void()> then) {
    QString why;
    if(!steamHideActive(&why)) {
        qInfo().noquote()<<"steam hide: not used ("+why+"); Steam starts and shows itself as it always did";
        if(then)then();
        return;
    }
    const QString key=steamRegistryKeyPath();
    const auto state=steamhide::readClientState(key);
    if(state.signedIn()){if(then)then();return;}
    steamStartWaiter_=std::move(then);
    steamStartTitle_=title;
    if(steamStarter_.running()){if(!title.isEmpty())steamStartShow(QObject::tr("Starting Steam..."));return;}   // an earlier (kiosk) start is still going
    steamhide::StartOptions options;
    options.steamExe=QDir(steamRoot_).filePath("steam.exe");
    options.hidden=true;
    options.registryKey=key;
    if(state.alive)options.timing.signInAfterMs=1500;   // already up and waiting: say so at once
    bool numeric=false;
    const int timeoutMs=qEnvironmentVariable("XMB_STEAM_HIDE_TIMEOUT_MS").toInt(&numeric);   // scripted-run seam
    if(numeric && timeoutMs>=500 && timeoutMs<=600000)options.timing.timeoutMs=timeoutMs;
    steamStarter_.begin(options);
}
void Shell::armSteamSweep(int milliseconds) {
    if(!steamHideActive())return;
    steamSweepUntil_=std::max(steamSweepUntil_,steamSweepClock_.elapsed()+milliseconds);
    if(!steamSweep_.isActive()){steamSweep_.start();QTimer::singleShot(0,this,&Shell::sweepSteamWindows);}
}
void Shell::sweepSteamWindows() {
    const qint64 now=steamSweepClock_.elapsed();
    // Once the title is running the overlay and Steam Input are in use, so the sweep ends shortly after.
    if(titleRunning() && steamSweepUntil_>now+10000)steamSweepUntil_=now+10000;
    if(now>=steamSweepUntil_ || !steamHideActive()){steamSweep_.stop();return;}
    const QString key=steamRegistryKeyPath();
    const auto state=steamhide::readClientState(key);
    if(!state.alive)return;
    if(steamAccountWatch_.observe(state.activeUser)) {
        // Steam reports a different signed-in account than the one the column shows (a sign-in that finished later,
        // or a switch made inside Steam while the sweep was armed).
        const QString id=steamIdFromActiveUser(state.activeUser);
        if(!id.isEmpty() && id!=steamId_) {
            const auto accounts=scanSteamAccounts(steamRoot_);
            QString persona;for(const auto& a:accounts)if(a.steamId64==id){persona=a.personaName;break;}
            steamLibraryAccountChanged(steamRefreshName({},persona,id));
        }
    }
    // A launch stalled on a Steam window the owner has to answer: nothing is hidden until it is released.
    const bool hold=steamStall_.holding();
    const auto result=steamhide::sweepWindows(steamhide::clientProcesses(key),state.activeUser!=0,!hold);
    for(const auto h:result.hiddenWindows)if(!steamHiddenWindows_.contains(h)){steamHiddenWindows_.push_back(h);if(steamHiddenWindows_.size()>64)steamHiddenWindows_.pop_front();}
    if(!hold && result.hidden>0) {
        qInfo().noquote()<<QStringLiteral("steam hide: hid %1 Steam window(s): %2").arg(result.hidden).arg(result.hiddenTitles.join(QStringLiteral("; ")));
        steamReturnFocus();
    }
    if(result.keepWindow && now-steamRaisedAt_>15000) {
        if(launchCover_)launchCover_->withdraw(QStringLiteral("Steam is showing a window the user must see"));
        steamRaisedAt_=now;
        if(result.keepIsSignIn)steamSignInRaised_=true;
        steamhide::raiseWindow(result.keepWindow);
        qInfo().noquote()<<QStringLiteral("steam hide: left \"%1\" on screen and brought it forward (%2)").arg(result.keepTitle,result.keepIsSignIn?QStringLiteral("sign-in"):QStringLiteral("message"));
        notify(QObject::tr("Steam"),result.keepIsSignIn?QObject::tr("Steam needs you to sign in"):QObject::tr("Steam is showing a message"));
    }
}
// A hidden Steam window had been in front: the game's window (when the title is already running) or the XMB goes back.
void Shell::steamReturnFocus() {
    if(titleRunning()) {
        QString dir;for(const auto& g:steamInstalled_.games)if(g.appId==steamGameId_){dir=g.installDirectory;break;}
        for(const auto& p:steamquit::selectGameProcesses(steamquit::snapshotProcesses(),dir,{quint32(QCoreApplication::applicationPid())}))
            if(const auto window=findMainWindow(p.pid)){steamhide::raiseWindow(window);qInfo().noquote()<<"steam hide: focus returned to the game window";return;}
        return;
    }
    emit foregroundRequested(QStringLiteral("a Steam window was hidden"));
}
// ---- Steam launch stall (steam_stall.h, audit/STEAM-LAUNCH-STALL.md) ----------------------------------------------
// Steam can answer `-applaunch` with a modal dialog of its own (Steam Cloud out of sync, an update prompt) and wait for
// the owner, with the launch cover and the fullscreen XMB over it. The pure machine decides; this carries it out.
quintptr Shell::xmbWindowHandle() const {
    QWidget* anchor=coverAnchor_?coverAnchor_():nullptr;
    return anchor?quintptr(anchor->window()->winId()):0;
}
QList<quint32> Shell::steamStallOwnerPids() const {
    QList<quint32> pids;
    if(steamFake()) {
        // Test seam: the stand-in named by XMB_STEAM_STALL_FAKE_STEAM plays Steam's client.
        const QString name=qEnvironmentVariable("XMB_STEAM_STALL_FAKE_STEAM");
        if(!name.isEmpty())for(const auto& p:steamquit::snapshotProcesses())if(p.name.compare(name,Qt::CaseInsensitive)==0)pids.push_back(p.pid);
        return pids;
    }
    const auto procs=steamhide::clientProcesses(steamRegistryKeyPath());
    for(auto it=procs.cbegin();it!=procs.cend();++it)pids.push_back(it.key());
    return pids;
}
void Shell::steamStallBegin(const QString& appId) {
    steamStallEnd();
    // Test runs against the fake Steam only watch when a stand-in plays Steam's client.
    if(steamFake() && qEnvironmentVariable("XMB_STEAM_STALL_FAKE_STEAM").isEmpty()){steamStall_=steamstall::Machine(steamstall::Timing::fromText("0"));return;}
    steamStall_=steamstall::Machine(steamstall::Timing::fromText(qEnvironmentVariable("XMB_STEAM_STALL_MS").toStdString()));
    steamStallClock_.start();
    steamStallRaised_.clear();steamStallCandidates_.clear();steamStallCandidateNames_.clear();steamHiddenWindows_.clear();
    steamStallXmbLowered_=false;
    steamStall_.begin(0);
    if(steamStall_.active())qInfo().noquote()<<QStringLiteral("steam-stall: command sent app=%1 stallAfterMs=%2 at=%3")
        .arg(appId).arg(steamStall_.timing().stallAfterMs).arg(QDateTime::currentMSecsSinceEpoch());
}
void Shell::steamStallTick(bool registryRunning,bool updating) {
    const qint64 now=steamStallClock_.elapsed();
    if(!steamStall_.wantsFacts(now))return;
    steamstall::Facts f;
    f.registryAppSeen=registryRunning;f.updating=updating;
    QString dir;for(const auto& g:steamInstalled_.games)if(g.appId==steamGameId_){dir=g.installDirectory;break;}
    if(!dir.isEmpty()) {
        const QString standIn=steamFake()?qEnvironmentVariable("XMB_STEAM_STALL_FAKE_STEAM"):QString();
        for(const auto& p:steamquit::selectGameProcesses(steamquit::snapshotProcesses(),dir,{quint32(QCoreApplication::applicationPid())})) {
            if(!standIn.isEmpty() && p.name.compare(standIn,Qt::CaseInsensitive)==0)continue;
            f.processSeen=true;
            if(findMainWindow(p.pid)){f.windowSeen=true;gameActivationNotice(p.pid);break;}
        }
    }
    if(steamStall_.wantsWindows()) {
        std::vector<uint32_t> pids;for(const auto pid:steamStallOwnerPids())pids.push_back(pid);
        std::vector<uint64_t> hidden;for(const auto h:steamHiddenWindows_)hidden.push_back(h);
        const auto facts=steamstall::enumerateWindows(pids,hidden);
        const auto selected=steamstall::selectWindows(facts,pids);
        steamStallCandidates_.clear();steamStallCandidateNames_.clear();
        bool fresh=false,primaryAlive=false;
        for(const auto h:selected) {
            steamStallCandidates_.push_back(h);
            for(const auto& w:facts)if(w.hwnd==h){steamStallCandidateNames_.push_back(QStringLiteral("\"%1\" [%2]").arg(QString::fromStdString(w.title),QString::fromStdString(w.className)));break;}
            if(!steamStallRaised_.contains(h))fresh=true;
            if(!steamStallRaised_.isEmpty() && h==steamStallRaised_.first())primaryAlive=true;
        }
        f.newSteamWindow=fresh;
        // Once raised, the first window raised (the dialog) is the one whose closing means the owner answered.
        f.steamWindows=steamStall_.raised()?((primaryAlive||fresh)?1:0):int(selected.size());
        f.xmbForeground=steamstall::isForeground(xmbWindowHandle());
    }
    steamStallApply(steamStall_.observe(now,f),steamGameId_);
}
void Shell::steamStallEnd() {
    const bool wasHolding=steamStall_.holding();
    steamStallApply(steamStall_.end(),QString());
    if(wasHolding)qInfo().noquote()<<"steam-stall: ended";
}
void Shell::steamStallApply(const steamstall::Step& step,const QString& appId) {
    using steamstall::Event;
    const qint64 epoch=QDateTime::currentMSecsSinceEpoch();
    if(step.has(Event::RegistrySeen))qInfo().noquote()<<QStringLiteral("steam-stall: Steam registry app id seen app=%1 after=%2 ms at=%3").arg(appId).arg(steamStall_.at(Event::RegistrySeen)).arg(epoch);
    if(step.has(Event::ProcessSeen))qInfo().noquote()<<QStringLiteral("steam-stall: game process seen after=%1 ms at=%2").arg(steamStall_.at(Event::ProcessSeen)).arg(epoch);
    if(step.has(Event::WindowSeen))qInfo().noquote()<<QStringLiteral("steam-stall: game window seen after=%1 ms at=%2").arg(steamStall_.at(Event::WindowSeen)).arg(epoch);
    if(step.has(Event::Stalled))qInfo().noquote()<<QStringLiteral("steam-stall: stall detected app=%1 after=%2 ms (Steam has not started the title) at=%3").arg(appId).arg(steamStall_.at(Event::Stalled)).arg(epoch);
    if(step.dropCover && launchCover_)launchCover_->dismiss(QStringLiteral("Steam is waiting for a response"));
    if(step.raise && !steamStallCandidates_.isEmpty()) {
        const quintptr xmb=xmbWindowHandle();
        if(!steamStallXmbLowered_){steamStallXmb_=steamstall::lowerXmb(xmb);steamStallXmbLowered_=true;}
        std::vector<uint64_t> order;
        // Windows raised before stay where they are; the new ones go on top of them, best first.
        for(const auto h:steamStallCandidates_)if(!steamStallRaised_.contains(h))order.push_back(h);
        bool foreground=false;
        const int n=steamstall::raiseWindows(order,&foreground);
        for(const auto h:order)steamStallRaised_.push_back(h);
        qInfo().noquote()<<QStringLiteral("steam-stall: Steam window raised count=%1 foreground=%2 xmbWasTopmost=%3 windows=%4 after=%5 ms at=%6")
            .arg(n).arg(foreground?1:0).arg(steamStallXmb_.wasTopmost?1:0).arg(steamStallCandidateNames_.join(QStringLiteral(", "))).arg(steamStall_.at(Event::Raised)).arg(epoch);
    }
    if(step.toast) {
        qInfo().noquote()<<QStringLiteral("steam-stall: no Steam window found to bring forward; telling the owner at=%1").arg(epoch);
        notify(QObject::tr("Steam"),QObject::tr("Steam is waiting for a response"));
    }
    if(step.release) {
        using steamstall::ReleaseReason;
        const bool startedNow=step.releaseReason==ReleaseReason::TitleStarted;
        qInfo().noquote()<<QStringLiteral("steam-stall: released (%1) at=%2").arg(QLatin1String(steamstall::releaseReasonName(step.releaseReason))).arg(epoch);
        // The title is up: whatever the XMB does for a running title stays in charge. Otherwise the XMB gets its window
        // state and the foreground (and with it the input focus) back.
        if(!startedNow) {
            if(steamStallXmbLowered_)steamstall::restoreXmb(xmbWindowHandle(),steamStallXmb_);
            emit foregroundRequested(QStringLiteral("Steam's window was dealt with"));
            QTimer::singleShot(400,this,[this]{
                qInfo().noquote()<<QStringLiteral("steam-stall: XMB foreground=%1 after release at=%2")
                    .arg(steamstall::isForeground(xmbWindowHandle())?1:0).arg(QDateTime::currentMSecsSinceEpoch());
            });
        }
        steamStallXmbLowered_=false;
        steamStallRaised_.clear();steamStallCandidates_.clear();steamStallCandidateNames_.clear();
    }
}
void Shell::startSteamClientInBackground() {
    if(!contentLoaded_){steamBackgroundStartPending_=true;return;}
    steamBackgroundStartPending_=false;
    QString why;
    if(!steamHideActive(&why)){qInfo().noquote()<<"steam hide: kiosk start skipped ("+why+")";return;}
    if(steamhide::readClientState(steamRegistryKeyPath()).signedIn()){qInfo()<<"steam hide: kiosk start: the Steam client is already running";armSteamSweep(8000);return;}
    qInfo()<<"steam hide: kiosk start: bringing up the hidden Steam client";
    ensureSteamClient(QString(),std::function<void()>());
}
void Shell::pollSteamGame() {
    if(steamGameId_.isEmpty()) { steamStallEnd(); steamWatch_.stop(); return; }
    auto state=steamAppState(steamStateKey(steamGameId_));
    // A non-Steam shortcut: when Steam's registry does not say Running, the shortcut's own executable (the same image
    // path, nothing else) running counts. Windows only; the snapshot is empty elsewhere.
    if(const SteamShortcut* shortcut=steamShortcutByGameId(steamShortcuts_,steamGameId_);
       shortcut && state.status!=SteamAppStatus::Running && state.status!=SteamAppStatus::Updating) {
        for(const auto& p:steamquit::snapshotProcesses())
            if(steamShortcutExeMatches(*shortcut,p.imagePath)){state.status=SteamAppStatus::Running;state.running=true;break;}
    }
    // Test seam (audit/STEAM-QUIT.md): with XMB_STEAM_FAKE=1 a stand-in game in a scratch library stands for Steam's registry,
    // and the title counts as running while any process runs from its install folder.
    if(steamFake()) {
        QString dir;for(const auto& g:steamInstalled_.games)if(g.appId==steamGameId_){dir=g.installDirectory;break;}
        state={};
        // XMB_STEAM_STALL_FAKE_STEAM names the stand-in that plays "Steam waiting on a dialog": it runs from the install folder but is not the title.
        const QString standIn=qEnvironmentVariable("XMB_STEAM_STALL_FAKE_STEAM");
        bool titleProcess=false;
        if(!dir.isEmpty())for(const auto& p:steamquit::selectGameProcesses(steamquit::snapshotProcesses(),dir,{quint32(QCoreApplication::applicationPid())}))
            if(standIn.isEmpty() || p.name.compare(standIn,Qt::CaseInsensitive)!=0){titleProcess=true;break;}
        state.running=qEnvironmentVariable("XMB_STEAM_FAKE_FORCE_RUNNING")==QLatin1String("1") || titleProcess;
        state.status=state.running?SteamAppStatus::Running:SteamAppStatus::Stopped;
    }
    steamStallTick(state.running,state.status==SteamAppStatus::Updating);
    constexpr qint64 startTimeoutMs=kSteamLaunchWaitMs;
    const bool wasSeen=steamTrack_.seenRunning;
    const auto t=steamTrackObservation(steamTrack_,state.status,steamWatchAge_.elapsed(),startTimeoutMs);
    steamTrack_=t.state;
    switch(t.action) {
    case SteamTrackAction::RestartWait:
        // A confirmed update before the title runs can take arbitrarily long; keep the launch
        // wait clock pinned to the most recent update tick so a long download does not expire it.
        steamWatchAge_.restart();
        return;
    case SteamTrackAction::ConfirmedRunning:
        if(!wasSeen)qInfo().noquote()<<"steam:"<<gameTitle_<<"is running";
        emit changed();
        return;
    case SteamTrackAction::Cleared:
        // First stopped observation after a run: drop the overlay, but one clear is only debounce
        // evidence and is not an exit (a launcher-to-game handover may clear the flag momentarily).
        clearInGame();
        emit changed();
        return;
    case SteamTrackAction::TimedOut: {
        // The launch wait expired without a confirmed run. The message names what was observed:
        // Steam's status could not be read, or Steam was readable but never reported the title running.
        steamStallEnd();
        steamWatch_.stop();const QString title=gameTitle_;steamGameId_.clear();gameTitle_.clear();
        controllerEnd("launch wait expired");
        clearInGame();
        if(launchCover_)launchCover_->titleEnded(QStringLiteral("Steam launch wait expired"));
        if(t.status==SteamAppStatus::Unavailable) {
            showMessage(title,"Steam's status could not be confirmed before the launch wait expired.",MessageKind::Page);
            qWarning().noquote()<<"steam:"<<title<<"launch observation timed out while Steam status was unavailable";
        } else {
            showMessage(title,"Steam did not confirm this title started before the launch wait expired.",MessageKind::Page);
            qWarning().noquote()<<"steam:"<<title<<"launch observation timed out without confirmed running";
        }
        emit changed();
        return;
    }
    case SteamTrackAction::Returned: {
        steamStallEnd();
        steamWatch_.stop();
        const QString title=gameTitle_;
        steamGameId_.clear();gameTitle_.clear();steamTrack_={};
        controllerEnd("Steam reported the title stopped");
        qInfo().noquote()<<"returned from"<<title<<"(Steam reported it stopped)";
        if(launchCover_)launchCover_->titleEnded(QStringLiteral("Steam reported it stopped"));
        clearInGame();
        if(quitStage_>0) {
            static const char* const stages[]={"none","cooperative (WM_CLOSE)","terminate","kill"};
            qInfo().noquote()<<"ingame: quit ended by stage"<<stages[std::clamp(quitStage_,0,3)]<<"(Steam cleared the running flag) title="+quitTitle_;
            quitStage_=0;quitTitle_.clear();
        }
        restoreFocus();
        emit changed();
        refreshContent();
        return;
    }
    case SteamTrackAction::KeepWatching:
        return;
    }
    return;
}
void Shell::restoreFocus() {
    // Returning from a title starts a fresh idle interval, as the media and dialog paths do.
    activity_.start();
}
// The launch cover (launch_cover.h, audit/GAME-LAUNCH-FADE.md). Only the three game-boot launch paths come here (an
// RPCS3 title, an imported game, a Steam title); a web app, a service or media never does.
void Shell::coverLaunch(const QString& title,bool steam,std::function<bool()> start) {
    if(!LaunchCover::enabled() || gameRunning() || (launchCover_ && launchCover_->active())){if(start)start();return;}
    if(!launchCover_) {
        launchCover_=new LaunchCover();
        launchCover_->setAnchor(coverAnchor_);
        connect(launchCover_,&LaunchCover::opaque,this,[this]{launchTimelineMark(launchplan::Timeline::Event::CoverOpaque);});
        connect(launchCover_,&LaunchCover::windowSeen,this,[this](quint32 pid){launchTimelineMark(launchplan::Timeline::Event::WindowSeen);gameActivationNotice(pid);});
        connect(qApp,&QCoreApplication::aboutToQuit,launchCover_,&QObject::deleteLater);
    }
    std::function<LaunchCover::Watch()> watch;
    if(steam) {
        // Steam's game is not our process: the processes running from the title's install folder (and their children)
        // stand for it, as Quit Game uses them. The snapshot opens every process, so it is refreshed once a second.
        auto cache=std::make_shared<std::pair<qint64,QList<quint32>>>(-10000,QList<quint32>{});
        auto clock=std::make_shared<QElapsedTimer>();clock->start();
        watch=[this,cache,clock]{
            if(steamGameId_.isEmpty())return LaunchCover::Watch{false,{}};
            if(clock->elapsed()-cache->first>=1000) {
                cache->first=clock->elapsed();cache->second.clear();
                QString dir;for(const auto& g:steamInstalled_.games)if(g.appId==steamGameId_){dir=g.installDirectory;break;}
                if(!dir.isEmpty())
                    for(const auto& p:steamquit::selectGameProcesses(steamquit::snapshotProcesses(),dir,{quint32(QCoreApplication::applicationPid())}))
                        cache->second.push_back(p.pid);
            }
            return LaunchCover::Watch{true,cache->second};
        };
    } else {
        watch=[this]{
            const quint32 root=runningTitlePid();
            return root?LaunchCover::Watch{true,LaunchCover::processTree(root)}:LaunchCover::Watch{false,{}};
        };
    }
    // Overlap: the animation still plays and the command is being issued now, so the cover is armed (invisible until the animation ends).
    const bool armed=launchMode_==launchplan::Mode::Overlap && GameBoot::active();
    launchCover_->begin(title,steam,GameBoot::launching(),std::move(start),std::move(watch),armed);
}
void Shell::gameActivationNotice(quint32 pid) {
    if(gameActivation_.running() || !pid || qEnvironmentVariable("XMB_ACTIVATE_GAME_WINDOW")==QLatin1String("0"))return;   // =0: the A/B switch
    gameActivationPid_=pid;gameActivationClock_.start();
    gameActivation_.begin(0);
    if(!gameActivation_.running())return;   // already finished for this launch
    if(!gameActivationTimer_.isActive()) {
        gameActivationTimer_.setInterval(250);
        connect(&gameActivationTimer_,&QTimer::timeout,this,&Shell::gameActivationTick,Qt::UniqueConnection);
        gameActivationTimer_.start();
    }
    gameActivationTick();
}
void Shell::gameActivationTick() {
    if(!gameActivation_.running()){gameActivationTimer_.stop();return;}
    const auto describe=[](const steamstall::ForegroundInfo& i){return QStringLiteral("%1 \"%2\"").arg(i.pid).arg(QString::fromStdString(i.title));};
    const quintptr hwnd=findMainWindow(gameActivationPid_);
    launchplan::ActivationFacts facts;
    facts.windowAlive=hwnd!=0;
    facts.titleEnded=steamGameId_.isEmpty();
    facts.inGameXmb=inGame_;
    facts.dialogHeld=steamStall_.holding();
    const auto before=steamstall::foregroundInfo();
    facts.gameForeground=before.pid==gameActivationPid_;
    const auto decision=gameActivation_.tick(gameActivationClock_.elapsed(),facts);
    const qint64 epoch=QDateTime::currentMSecsSinceEpoch();
    if(decision.action==launchplan::ActivationAction::Activate) {
        const bool ok=steamstall::activateWindow(hwnd);
        const auto after=steamstall::foregroundInfo();
        qInfo().noquote()<<QStringLiteral("launch-timing: activate game window attempt=%1 hwnd=0x%2 pid=%3 foregroundBefore=%4 foregroundAfter=%5 ok=%6 at=%7")
            .arg(decision.attempt).arg(quint64(hwnd),0,16).arg(gameActivationPid_).arg(describe(before),describe(after)).arg(ok?1:0).arg(epoch);
    } else if(decision.action==launchplan::ActivationAction::Done) {
        gameActivationTimer_.stop();
        qInfo().noquote()<<QStringLiteral("launch-timing: activate game window done (%1) attempts=%2 foreground=%3 at=%4")
            .arg(QLatin1String(decision.why)).arg(decision.attempt).arg(describe(before)).arg(epoch);
    }
}
void Shell::launchTimelineMark(launchplan::Timeline::Event event) {
    if(event!=launchplan::Timeline::Event::Press && !launchTimeline_.has(launchplan::Timeline::Event::Press))return;
    if(launchTimeline_.mark(event,launchTimelineClock_.elapsed()))
        qInfo().noquote()<<QString::fromStdString(launchTimeline_.line())+QStringLiteral(" at=%1").arg(QDateTime::currentMSecsSinceEpoch());
}
void Shell::commitSteamLaunch(const Entry& entry) {
    using launchplan::Timeline;
    // Open pressed again while the animation of this launch plays: not a second launch.
    if(GameBoot::active()){qInfo().noquote()<<"launch: ignored a second Open on"<<entry.title<<"while its game-boot animation plays";return;}
    launchplan::Inputs in;
#ifdef Q_OS_WIN
    in.steam=true;   // elsewhere the steam:// hand-off has no cover and no watch
#endif
    in.coverEnabled=LaunchCover::enabled();
    in.animationAvailable=GameBoot::available();
    in.afterAnimationRequested=launchplan::afterAnimationRequested(qEnvironmentVariable("XMB_LAUNCH_AFTER_BOOT_ANIM").toStdString());
    launchMode_=launchplan::choose(in);
    launchTimeline_.reset(launchMode_);launchTimelineClock_.start();
    launchTimelineMark(Timeline::Event::Press);
    qInfo().noquote()<<QStringLiteral("launch: order=%1 title=\"%2\" (cover=%3 animation=%4 afterAnimationSwitch=%5)")
        .arg(QLatin1String(launchplan::modeName(launchMode_)),entry.title).arg(in.coverEnabled?1:0).arg(in.animationAvailable?1:0).arg(in.afterAnimationRequested?1:0);
    if(launchMode_==launchplan::Mode::Overlap &&
       GameBoot::beginOverlapped([this,entry]{startSteamTracked(entry.value,entry.title);},
           [this]{launchTimelineMark(Timeline::Event::AnimationEnd);if(launchCover_)launchCover_->reveal(QStringLiteral("the game-boot animation ended"));}))return;
    launchMode_=launchplan::Mode::AfterAnimation;
    GameBoot::begin([this,entry]{launchTimelineMark(Timeline::Event::AnimationEnd);startSteamTracked(entry.value,entry.title);});
}
bool Shell::launchCoverPress(const QString& why) {
    if(!launchCover_ || !launchCover_->active() || launchCover_->armed())return false;
    launchCover_->press(why);
    return true;
}
void Shell::launch(const Entry& entry) {
    stopPreviewAudio();
    const QString emulator=emulatorPath();
    gameIsRpcs3_=true;
    if(emulator.isEmpty() || !startTracked(emulator,{"--no-gui",entry.value},QFileInfo(emulator).absolutePath(),entry.title)) {
        gameIsRpcs3_=false;
        if(emulator.isEmpty())showMessage(entry.title,"RPCS3 could not be started.",MessageKind::Page);
        return;
    }
}
// The account's own Steam library collections turn the owned list into the user's own
// groups; the label is what the XMB row shows under the title.
QString Shell::collectionLabel(const QString& appId) const {
    QStringList names;
    for(const auto& collection:collections_)if(collection.appIds.contains(appId))names.push_back(collection.name);
    return names.join(QStringLiteral(", "));
}
// The one state of a Steam title (steam_title_state.h), built from what the shell already holds: the installed
// manifest (StateFlags, buildid, BetaKey), the account's owned list, Steam's download queue as the background poll last
// saw it, and the latest public buildid from the client's cached app info. Launch tracking is deliberately not fed in
// here: the launch and quit paths own those states and the rows do not redraw on them.
SteamTitleView Shell::steamTitleView(const QString& appId) const {
    SteamTitleFacts facts;
    for(const auto& game:steamInstalled_.games)if(game.appId==appId) {
        facts.installed=true;facts.stateFlags=game.stateFlags;facts.installedBuildId=game.buildId;facts.betaKey=game.betaKey;
        break;
    }
    facts.latestBuildId=steamLatestBuilds_.value(appId);
    facts.owned=facts.installed || std::any_of(ownedGames_.cbegin(),ownedGames_.cend(),[&](const OwnedGame& g){return g.appId==appId;});
    const auto download=watchedSteamDownloads_.constFind(appId);
    if(download!=watchedSteamDownloads_.cend()) {
        if(download->active)facts.queue=SteamQueueState::Active;
        else if(download->paused)facts.queue=SteamQueueState::Paused;
        else if(download->queued)facts.queue=SteamQueueState::Queued;
        const bool counters=(download->state==QLatin1String("staging")?download->bytesToStage:download->bytesToDownload)>0;
        if(facts.queue!=SteamQueueState::None && counters)facts.queueFraction=download->fraction();
    }
    return steamTitleState(facts);
}
QString Shell::steamTitleRowDetail(const QString& appId,const QString& label) const {
    return xmb::steamTitleRowDetail(steamTitleView(appId),label);
}
bool Shell::stageOwnedForRefresh() const {
    // Only ask Valve when a key exists and no request is already running; the loaded
    // handler compares a signature so a rescan does not loop.
    return SteamOwned::hasApiKey() && !ownedInFlight_;
}
void Shell::refreshOwnedGames() {
    if(!SteamOwned::hasApiKey() || ownedInFlight_)return;
    ownedInFlight_=true;
    steamOwned_.refresh(steamId_);
}
// Steam is signed in as a different account: everything the column derives from the old one is dropped, then the
// library is read again (refreshContent re-scans installs, play records, family and artwork for the new account;
// the owned list and collections come from Valve: the end of that pass calls refreshOwnedGames with the new steamId_).
void Shell::steamLibraryAccountChanged(const QString& name) {
    qInfo().noquote()<<QStringLiteral("steam: account changed (%1); refreshing the library").arg(name);
    resetSteamAccountState();   // owned list, collections, play records, family, in-flight request, open library pages
    steamRefreshNotice_=name;
    refreshContent();
}
void Shell::retryArtwork() {
    rawgArtwork_->resetBackoff();
    importedArt_->resetBackoff();
    refreshContent();
}
// Distinct titles the Steam library knows about: installed and owned.
// The Game column and the All Games folder show this as their detail count.
int Shell::steamTitleCount() const {
    QSet<QString> ids;
    for(const auto& game:steamInstalled_.games)ids.insert(game.appId);
    for(const auto& game:ownedGames_)ids.insert(game.appId);
    return ids.size();
}
// The distinct titles the All Titles folder lists: installed and owned, without Steam's own hidden games (R-L5). The
// hub's "N owned" figure stays steamTitleCount(): hiding a game does not un-own it.
int Shell::steamVisibleTitleCount() const {
    const QSet<QString> hidden=steamHiddenAppIds(baseCollections_);
    QSet<QString> ids;
    for(const auto& game:steamInstalled_.games)if(!hidden.contains(game.appId))ids.insert(game.appId);
    for(const auto& game:ownedGames_)if(!hidden.contains(game.appId))ids.insert(game.appId);
    return ids.size();
}
// A Steam title's transparent logo for PS3-style tiles (logo_tiles.h): the Steam client's own cached logo first, then
// this build's CDN copy. Null when the look is off or no logo is on disk; never touches the network.
static QImage steamLogoFor(const QString& steamRoot,const QString& cacheDir,const QString& appId) {
    if(!logoTiles::enabled())return {};
    QString path=logoTiles::clientLogoPath(steamRoot,appId);
    if(path.isEmpty()) {
        const QString own=logoTiles::cachedLogoPath(cacheDir,appId);
        if(!own.isEmpty() && QFileInfo(own).size()>0)path=own;
    }
    return logoTiles::loadLogo(path);
}
// Rows inside a Steam library folder. Built on demand so a 280-title library does not
// cost anything until the folder is opened; only a bounded number of cached thumbnails
// are decoded here.
QVector<Entry> Shell::steamFolderEntries(const QString& mode) const {
    QVector<Entry> rows;
    const QString cache=QDir(dataDirectory_).filePath("cache/steam");
    int decoded=0;
    // This build's own header cache first, then the Steam client's library cache for the same app.
    const auto headerPath=[&](const QString& appId)->QString {
        const QString own=SteamArtwork::cachePath(cache,appId);
        if(QFileInfo::exists(own))return own;
        const QString steam=QDir(steamRoot_).filePath(QStringLiteral("appcache/librarycache/%1/header.jpg").arg(appId));
        return QFileInfo::exists(steam)?steam:own;
    };
    const auto add=[&](const QString& appId,const QString& title,const QString& detail,Action action) {
        auto e=item("steam:"+appId,title,"game_tex_default_ps3","explore_plugin_full",action,appId);
        // No last-played date or play time on the row (owner direction 2026-11-23); the Triangle panel still has them.
        const QString fullDetail=detail;
        // Inside a page these are ordinary items, not the category column's wide provider
        // tiles: a gameTile row here is laid out at the wide-tile size and lands out of
        // alignment. Artwork is centre-cropped to a square for the same reason.
        e.gameTile=false;e.detail=fullDetail;
        // PS3 look: the title's own transparent logo, letterboxed on a square so the row keeps the item-icon layout
        // (a wide image would turn it into a tile). Titles without one fall through to the centre-cropped header.
        if(decoded<64) {
            const QImage logo=steamLogoFor(steamRoot_,cache,appId);
            if(!logo.isNull()){e.artwork=logoTiles::onSquare(logo);e.logoArt=true;++decoded;rows.push_back(std::move(e));return;}
        }
        if(decoded<64) {
            QImageReader reader(headerPath(appId));
            if(reader.canRead()) {
                const auto size=reader.size();
                if(size.isValid() && size.width()<=16384 && size.height()<=16384) {
                    reader.setScaledSize(size.scaled(512,288,Qt::KeepAspectRatio));
                    const auto image=reader.read();
                    if(!image.isNull()) {
                        const int side=std::min(image.width(),image.height());
                        e.artwork=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side);
                        ++decoded;
                    }
                }
            }
        }
        rows.push_back(std::move(e));
    };
    // The detail line of an installed or not-installed row, from the title's one state (steam_title_state.h): a collection
    // label, "Update required", "Installing 43%" and so on. Installed with no label keeps its old "Installed" text here.
    const auto installedDetail=[&](const QString& appId)->QString {
        const QString text=steamTitleRowDetail(appId,collectionLabel(appId));
        return text.isEmpty()?QObject::tr("Installed"):text;
    };
    const auto notInstalledDetail=[&](const QString& appId)->QString {
        const QString text=steamTitleRowDetail(appId,collectionLabel(appId));
        return text.isEmpty()?QObject::tr("Not installed"):text;
    };
    // Folder rows only: no artwork decode and no app-id artwork request, because the value
    // is a folder mode string rather than an app id.
    // A folder wears an icon of what it holds: Steam's own icon for All Titles, a 2x2 mosaic of its first four
    // titles' cached headers for a collection, a download glyph for Not Installed.
    const auto mosaic=[&](const QStringList& appIds)->QImage {
        QVector<QImage> tiles;
        for(const auto& appId:appIds) {
            if(tiles.size()>=4)break;
            QImageReader reader(headerPath(appId));
            const auto size=reader.size();
            if(!reader.canRead() || !size.isValid() || size.width()>16384 || size.height()>16384)continue;
            reader.setScaledSize(size.scaled(256,256,Qt::KeepAspectRatioByExpanding));
            const QImage image=reader.read();
            if(image.isNull())continue;
            const int side=std::min(image.width(),image.height());
            tiles.push_back(image.copy((image.width()-side)/2,(image.height()-side)/2,side,side).scaled(124,124,Qt::IgnoreAspectRatio,Qt::SmoothTransformation));
        }
        if(tiles.isEmpty())return {};
        if(tiles.size()==1)return tiles.first().scaled(256,256,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        QImage out(256,256,QImage::Format_ARGB32_Premultiplied);out.fill(Qt::transparent);
        QPainter p(&out);p.setRenderHint(QPainter::SmoothPixmapTransform);
        for(int i=0;i<4;++i) {
            const QImage& tile=tiles[i%tiles.size()];
            p.drawImage(QPointF(2+(i%2)*130,2+(i/2)*130),tile);
        }
        return out;
    };
    const auto addFolder=[&](const QString& id,const QString& title,const QString& detail,const QString& folderMode,
                             const QImage& icon=QImage()) {
        auto e=item(id,title,"item_tex_plain_folder","explore_plugin_full",Action::SteamFolder,folderMode);
        e.detail=detail;
        if(!icon.isNull()){e.artwork=icon;e.iconSized=true;}
        rows.push_back(std::move(e));
    };
    // Title lookups shared by every folder mode. An installed title wins over its owned
    // entry because the local manifest title is the one the console shows.
    QHash<QString,QString> installedTitles,ownedTitles;
    QSet<QString> customGameIds;
    for(const auto& game:steamInstalled_.games)installedTitles.insert(game.appId,game.title);
    for(const auto& game:ownedGames_)ownedTitles.insert(game.appId,game.title);
    for(const auto& app:contentApps_)if(app.kind=="game")customGameIds.insert(QStringLiteral("custom:")+app.id);
    // Steam's own hidden games (R-L5): out of every list here except the Hidden folder itself.
    const QSet<QString> hiddenIds=steamHiddenAppIds(baseCollections_);
    const auto isKnown=[&](const QString& appId) {
        return installedTitles.contains(appId) || ownedTitles.contains(appId) || customGameIds.contains(appId);
    };
    const auto titleFor=[&](const QString& appId)->QString {
        if(installedTitles.contains(appId))return installedTitles.value(appId);
        if(ownedTitles.contains(appId))return ownedTitles.value(appId);
        if(appId.startsWith(QLatin1String("custom:"))) {
            const QString id=appId.mid(7);
            for(const auto& app:contentApps_)if(app.id==id)return app.title;
        }
        return appId;
    };
    if(mode=="installed") {
        for(const auto& game:steamInstalled_.games) {
            if(hiddenIds.contains(game.appId))continue;
            add(game.appId,game.title,installedDetail(game.appId),Action::LaunchSteam);
        }
    } else if(mode=="library") {
        // Everything that is not installed.
        for(const auto& game:ownedGames_) {
            if(game.installed || hiddenIds.contains(game.appId))continue;
            add(game.appId,game.title,notInstalledDetail(game.appId),Action::InstallSteam);
        }
    } else if(mode=="all") {
        // The All Games folder page: an All Titles folder, then one folder per Steam
        // collection that has at least one known title (collections are already in
        // collection-name order), then the Not Installed folder.
        addFolder("steam-folder-all-titles",QObject::tr("All Titles"),QString::number(steamVisibleTitleCount()),"all-titles",
                  serviceIcons::steam(steamRoot_));
        for(const auto& collection:collections_) {
            const bool hiddenFolder=steamIsHiddenCollection(collection);
            const auto listed=[&](const QString& appId){return isKnown(appId) && (hiddenFolder || !hiddenIds.contains(appId));};
            int known=0;
            for(const auto& appId:collection.appIds)if(listed(appId))++known;
            if(known<=0)continue;
            QStringList known4;
            for(const auto& appId:collection.appIds){if(listed(appId))known4<<appId;if(known4.size()>=8)break;}
            addFolder("steam-folder-collection:"+collection.id,collection.name,QString::number(known),
                "collection:"+collection.id,mosaic(known4));
        }
        const int ownedNotInstalled=int(std::count_if(ownedGames_.cbegin(),ownedGames_.cend(),
            [&](const OwnedGame& game){return !game.installed && !hiddenIds.contains(game.appId);}));
        if(ownedNotInstalled>0)
            addFolder("steam-folder-library",QObject::tr("Not Installed"),QString::number(ownedNotInstalled),"library",glyphs::download());
    } else if(mode=="all-titles") {
        // Every title the library knows: installed rows launch, the rest install. An app
        // can be installed and owned at once, so a seen set keeps each app id once.
        QSet<QString> listed;
        for(const auto& game:steamInstalled_.games) {
            if(hiddenIds.contains(game.appId))continue;
            listed.insert(game.appId);
            add(game.appId,game.title,installedDetail(game.appId),Action::LaunchSteam);
        }
        for(const auto& game:ownedGames_) {
            if(game.installed || listed.contains(game.appId) || hiddenIds.contains(game.appId))continue;
            listed.insert(game.appId);
            add(game.appId,game.title,notInstalledDetail(game.appId),Action::InstallSteam);
        }
    } else if(mode.startsWith("collection:")) {
        // A collection page keeps the collection's own app order; titles can belong to
        // several collections, so the same app id may appear in more than one folder.
        const QString collectionId=mode.mid(QStringLiteral("collection:").size());
        const auto found=std::find_if(collections_.cbegin(),collections_.cend(),
            [&](const SteamCollection& collection){return collection.id==collectionId;});
        if(found==collections_.cend())return rows;
        const bool hiddenFolder=steamIsHiddenCollection(*found);
        for(const auto& appId:found->appIds) {
            if(!isKnown(appId) || (!hiddenFolder && hiddenIds.contains(appId)))continue;
            if(appId.startsWith(QLatin1String("custom:"))) {
                const QString customId=appId.mid(7);
                const QString label=collectionLabel(appId);
                auto e=item(appId,titleFor(appId),"game_tex_default_ps3","explore_plugin_full",Action::LaunchApp,customId);
                e.detail=label.isEmpty()?QObject::tr("Imported game"):label;
                rows.push_back(std::move(e));
                continue;
            }
            if(installedTitles.contains(appId)) {
                add(appId,titleFor(appId),installedDetail(appId),Action::LaunchSteam);
            } else if(ownedTitles.contains(appId)) {
                add(appId,titleFor(appId),notInstalledDetail(appId),Action::InstallSteam);
            }
        }
    }
    return rows;
}
void Shell::openSteamFolder(const QString& mode) {
    QString title;
    if(mode=="all")title=QObject::tr("All Games");
    else if(mode=="all-titles")title=QObject::tr("All Titles");
    else if(mode=="installed")title=QObject::tr("Installed Games");
    else if(mode.startsWith("collection:")) {
        const QString collectionId=mode.mid(QStringLiteral("collection:").size());
        for(const auto& collection:collections_)if(collection.id==collectionId){title=collection.name;break;}
        if(title.isEmpty())title=QObject::tr("Collection");
    } else title=QObject::tr("Not Installed");
    QElapsedTimer timer;timer.start();
    Page page;page.title=title;page.entries=steamFolderEntries(mode);
    if(qEnvironmentVariableIsSet("XMB_STEAM_ARTWORK_LOG"))
        qInfo()<<"steam folder"<<mode<<page.entries.size()<<"rows built in"<<timer.elapsed()<<"ms";
    // Rows without cached art ask for their store header in the background; the loaded handler
    // fills the open page, so a folder shows placeholders instead of blocking on 275 decodes.
    {
        QStringList missing;
        for(const auto& e:page.entries)
            if(e.action!=Action::SteamFolder && e.artwork.isNull())missing.push_back(e.value);
        if(!missing.isEmpty() && qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())steamArtwork_->refresh(missing);
        QStringList logoWanted;
        for(const auto& e:page.entries)if(e.action!=Action::SteamFolder && !e.logoArt)logoWanted.push_back(e.value);
        if(!logoWanted.isEmpty() && qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())steamArtwork_->requestLogos(logoWanted);
    }
    // Verification hook: a folder open writes its own row list next to the catalogue dump.
    if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        QJsonArray rows;
        for(const auto& e:page.entries)rows.push_back(QJsonObject{{"id",e.id},{"title",e.title},{"detail",e.detail},
            {"action",int(e.action)},{"hasArtwork",!e.artwork.isNull()}});
        QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".folder.json");
        if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(QJsonObject{{"folder",mode},{"title",title},
            {"rows",rows},{"count",rows.size()}}).toJson());
    }
    // The firmware's own empty-list line (explore_plugin_full msg_error_no_content), drawn as a list row
    // in the label column rather than as a dialog (audit/DIALOGS-FIRMWARE.md D3).
    if(page.entries.isEmpty()){
        showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
        emit changed();return;
    }
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::openManageHub() {
    Page page;page.title=QObject::tr("Manage");
    {
        auto e=item("content:refresh",QObject::tr("Refresh Game Library"),"item_tex_plain_folder",
            QStringLiteral("explore_plugin_full"),Action::RefreshContent);
        page.entries.push_back(std::move(e));
    }
    {
        auto e=item("content:import",QObject::tr("Import Games and Apps"),"item_tex_plain_folder",
            QStringLiteral("explore_plugin_full"),Action::ImportApps);
        page.entries.push_back(std::move(e));
    }
    {
        // Add a Game (add_game_shell.cpp): the controller-driven local-game add flow, so a game can be added
        // from the couch without the desktop registration dialog (which a pad cannot drive).
        auto e=item("content:addgame",QObject::tr("Add a Game"),"item_tex_plain_folder",
            QStringLiteral("explore_plugin_full"),Action::AddGame);
        e.detail=QObject::tr("Choose an .exe, name it and add it to the Game column");
        page.entries.push_back(std::move(e));
    }
    pages_.push_back(std::move(page));
    emit changed();
}
// --- Download Management --------------------------------------------------------------------------
// The firmware's Network column carries seg_dlctrl, an ese://download_control query the console's
// download plugin answers with its queue (audit/XMBML-NETWORK.md). This build has no console queue,
// but Steam writes the same facts into its own files (audit/STEAM-DOWNLOADS.md), so the row opens a
// page built from scanSteamDownloads(): one row per download in the scanner's order (active -> paused
// -> queued -> pending), with the scanner's own state text and its byte counters. Nothing is invented:
// no counters means no percentage, an empty queue says so, and a scan that cannot find Steam reports
// the scanner's error. F5 rebuilds the page in place (Shell::reloadSteamDownloads).
namespace {
QString downloadSize(qint64 bytes) {
    if(bytes<=0)return QStringLiteral("0 B");
    static const char* const units[]={"B","KB","MB","GB","TB"};
    double value=double(bytes);int unit=0;
    while(value>=1024.0 && unit<4){value/=1024.0;++unit;}
    if(unit==0)return QStringLiteral("%1 B").arg(bytes);
    return QStringLiteral("%1 %2").arg(QString::number(value,'f',unit>=2?1:0)).arg(QString::fromLatin1(units[unit]));
}
// The counters the scanner keeps for the phase the state names, turned into the same fraction() the
// scanner exposes: staged/toStage while staging, otherwise downloaded/toDownload. No counters means
// Steam published none for this phase, so no percentage is shown rather than a made-up zero.
QString downloadProgressText(const SteamDownload& download) {
    qint64 done=download.bytesDownloaded,total=download.bytesToDownload;
    if(download.state==QLatin1String("staging")){done=download.bytesStaged;total=download.bytesToStage;}
    if(total<=0)return {};
    return QStringLiteral("%1% (%2 of %3)").arg(qRound(download.fraction()*100.0))
        .arg(downloadSize(done),downloadSize(total));
}
// The Download Management row's status in the console's own words (explore_plugin_full msg_variable_*: "%1%% Downloading...",
// "%1%% Paused", "%1%% Pending"). Steam's install phase after the transfer has no row string on the console; it is shown as the
// first line of game_ext_plugin's msg_install_pls_wait ("Installing...") after the same percentage.
QString ps3DownloadStatus(Assets& assets,const SteamDownload& download) {
    const int percent=std::min(99,int(qRound(download.fraction()*100.0)));
    const auto firmware=[&](const char* key,const QString& fallback) {
        return assets.text(QStringLiteral("explore_plugin_full"),QLatin1String(key),fallback)
            .replace(QStringLiteral("%%"),QStringLiteral("%")).replace(QStringLiteral("%1"),QString::number(percent));
    };
    if(download.paused)return firmware("msg_variable_download_pausing",QStringLiteral("%1%% Paused"));
    if(download.state==QLatin1String("downloading"))return firmware("msg_variable_downloading",QStringLiteral("%1%% Downloading..."));
    if(download.state==QLatin1String("staging") || download.state==QLatin1String("updating"))
        return QString::number(percent)+QStringLiteral("% ")+assets.text(QStringLiteral("game_ext_plugin"),QStringLiteral("msg_install_pls_wait"),
            QStringLiteral("Installing...")).section(QLatin1Char(0x0A),0,0);
    return firmware("msg_variable_download_waiting",QStringLiteral("%1%% Pending"));
}
// What the row's options can do: Steam's console starts or resumes one title (+app_install), but it has no
// per-title pause (audit/STEAM-CLI.md), so no Pause is offered rather than a button that could not work.
QString downloadControlNote() {
    return QStringLiteral("Start/resume from the options menu; pause in Steam (Steam has no per-title pause command).");
}
// The information page a row opens: "Title", blank line, then the "Key: value" rows the existing
// information layout detects (src/view.cpp, drawScene).
QString downloadInformationText(const SteamDownload& download) {
    // Status, how far it has got, and where to act on it. The raw Steam state word and the second byte
    // line repeated the first two rows, so they are gone; Steam's per-title pause and resume are used in
    // Steam itself.
    const bool counters=(download.state==QLatin1String("staging")?download.bytesToStage:download.bytesToDownload)>0;
    QStringList rows;
    rows<<QStringLiteral("Status: ")+steamDownloadStateText(download);
    rows<<QStringLiteral("Progress: ")+(counters?downloadProgressText(download):QStringLiteral("Steam has not reported any yet"));
    rows<<QStringLiteral("Steam App ID: ")+download.appId;
    rows<<QStringLiteral("Resume: Triangle > Resume Download. Pause: in Steam (Steam has no per-title pause)");
    return download.title+QStringLiteral("\n\n")+rows.join('\n');
}
}
QVector<Entry> Shell::steamDownloadRows(QString& error,bool seerr) {
    error.clear();
    // Seerr's media requests are their own page: no Steam scan, no game jobs.
    if(seerr) {
        QVector<Entry> rows=seerrDownloadRows();
        if(rows.isEmpty())error=QObject::tr("Seerr is not set up. Set it up in TV/Video Services > Seerr.");
        return rows;
    }
    QElapsedTimer timer;timer.start();
    QVector<SteamDownload> downloads=scanSteamDownloads(QString(),&error);
    // SteamCMD's own jobs come first. While one exists the page is not an error page, even when the Steam client's
    // files cannot be read: the job is still real.
    QVector<Entry> rows=releaseJobRows()+steamCmdJobRows();
    if(!rows.isEmpty())error.clear();
    steamDownloadStates_.clear();
    for(const auto& download:downloads)steamDownloadStates_.insert(download.appId,download.state);
    const int jobRowCount=int(rows.size());
    rows.reserve(rows.size()+downloads.size());
    const QString cache=QDir(dataDirectory_).filePath("cache/steam");
    int decoded=0;
    for(const auto& download:downloads) {
        // A Steam download can be watched but not started, stopped, paused or resumed from here: Steam's
        // command surface has no per-title command for any of those (audit/STEAM-CLI.md), so the row
        // opens its own facts instead of a fabricated control.
        auto e=item("download:"+download.appId,download.title,"tex_dl_dst_game","explore_category_network",
            Action::Information);
        e.detail=ps3DownloadStatus(assets_,download);
        e.value=downloadInformationText(download);
        // The row icon is the app's own cached Steam header, exactly as the library folder rows get it:
        // bounded, centre-cropped to a square, and simply absent when nothing is cached.
        if(decoded<64) {
            QImageReader reader(SteamArtwork::cachePath(cache,download.appId));
            if(reader.canRead()) {
                const auto size=reader.size();
                if(size.isValid() && size.width()<=16384 && size.height()<=16384) {
                    reader.setScaledSize(size.scaled(512,288,Qt::KeepAspectRatio));
                    const auto image=reader.read();
                    if(!image.isNull()) {
                        const int side=std::min(image.width(),image.height());
                        e.artwork=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side);
                        ++decoded;
                    }
                }
            }
        }
        rows.push_back(std::move(e));
    }
    const QString message=!error.isEmpty()?error:rows.isEmpty()?assets_.text("explore_plugin_full","msg_no_download_content",QObject::tr("There are no downloads.")):QString{};
    qInfo().noquote()<<QStringLiteral("steam downloads: scanned %1 row(s) in %2 ms%3")
        .arg(downloads.size()).arg(timer.elapsed())
        .arg(error.isEmpty()?QString{}:QStringLiteral(", error: ")+error);
    // Verification hook: the download page dumps next to the catalogue and the store/folder pages
    // (<dump>.dl.json), including the honest empty and error cases so a script can check them.
    if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        QJsonArray list;
        for(int i=0;i<downloads.size();++i) {
            const auto& download=downloads[i];
            list.push_back(QJsonObject{{"id","download:"+download.appId},{"appId",download.appId},
                {"title",download.title},{"state",download.state},{"text",steamDownloadStateText(download)},
                {"detail",ps3DownloadStatus(assets_,download)},{"note",downloadControlNote()},
                {"bytesDownloaded",double(download.bytesDownloaded)},
                {"bytesToDownload",double(download.bytesToDownload)},
                {"bytesStaged",double(download.bytesStaged)},{"bytesToStage",double(download.bytesToStage)},
                {"fraction",download.fraction()},{"active",download.active},
                {"paused",download.paused},{"queued",download.queued},
                {"hasArtwork",!rows.value(jobRowCount+i).artwork.isNull()}});
        }
        QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".dl.json");
        if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(QJsonObject{{"page","dl"},
            {"title",assets_.text("explore_plugin_full","msg_download_control",QObject::tr("Download Management"))},{"rows",list},{"count",list.size()},
            {"error",error},{"message",message}}).toJson());
    }
    return rows;
}
void Shell::openSteamDownloads(bool seerr) {
    if(seerr)refreshSeerrDownloads();
    QString error;
    auto rows=steamDownloadRows(error,seerr);
    const QString title=seerr?QObject::tr("Seerr Downloads"):assets_.text("explore_plugin_full","msg_download_control",QObject::tr("Download Management"));
    if(!error.isEmpty()) {
        qWarning().noquote()<<"steam downloads: page unavailable:"<<error;
        showMessage(title,error,MessageKind::Page);
        emit changed();
        return;
    }
    if(rows.isEmpty()) {
        qInfo().noquote()<<"steam downloads: page empty (nothing is downloading)";
        showMessage(assets_.text("explore_plugin_full","msg_no_download_content",QObject::tr("There are no downloads.")),MessageKind::Inline);
        emit changed();
        return;
    }
    qInfo().noquote()<<QStringLiteral("steam downloads: page opened with %1 row(s)").arg(rows.size());
    Page page;page.title=title;page.entries=std::move(rows);page.downloads=true;page.seerrDownloads=seerr;
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::startSteamClientDownload(const QString& appId,const QString& title,bool resume) {
    bool numeric=false;appId.toULongLong(&numeric);
    const QString exe=steamRoot_.isEmpty()?QString{}:QDir(steamRoot_).filePath(QStringLiteral("steam.exe"));
    if(!numeric || exe.isEmpty() || !QFileInfo(exe).isFile()) {
        showMessage(title,QObject::tr("Steam is not installed, so this download cannot be started."),MessageKind::Page);
        emit changed();
        return;
    }
    // The client console's install command reaches the running client through a forwarder that exits at once; Steam
    // queues the title (or picks a paused one back up) in its own download machinery. No second login, no dialog
    // this build has to answer.
    // Steam writes the outcome to logs/content_log.txt ("Failed installing AppID <id> (No subscription)"); only what it
    // appends after this request is read back.
    const QString contentLog=QDir(steamRoot_).filePath(QStringLiteral("logs/content_log.txt"));
    const qint64 logOffset=QFileInfo(contentLog).size();
    const bool started=QProcess::startDetached(exe,{QStringLiteral("+app_install"),appId});
    qInfo().noquote()<<QStringLiteral("steam downloads: %1 app=%2 via +app_install started=%3")
        .arg(resume?QStringLiteral("resume"):QStringLiteral("start"),appId).arg(started);
    if(!started) {
        showMessage(title,QObject::tr("Steam could not be asked to download this game."),MessageKind::Page);
        emit changed();
        return;
    }
    // +app_install brings Steam's own window forward (its Downloads page) and the XMB loses the foreground. The same
    // sweep a game launch arms hides that window and hands the foreground back; a Steam window the owner must answer
    // (an install dialog, a sign-in) is left up and raised instead. With Background Mode off nothing is hidden, but the
    // XMB still takes the foreground back once Steam has shown its window.
    if(steamHideActive())armSteamSweep(15000);
    else QTimer::singleShot(2500,this,[this]{if(!titleRunning())emit foregroundRequested(QStringLiteral("Steam opened its window for a download"));});
    notify(assets_.text("explore_plugin_full","msg_download_control",QObject::tr("Download Management")),
           (resume?QObject::tr("Asked Steam to resume %1."):QObject::tr("Asked Steam to download %1.")).arg(title),
           QStringLiteral("tex_notification_info"));
    QTimer::singleShot(3000,this,[this]{reloadSteamDownloads();});
    // Say plainly when Steam did not act on it: the row still paused (or still absent for a new install) after a while.
    QPointer<Shell> self(this);
    QTimer::singleShot(20000,this,[self,appId,title,resume,contentLog,logOffset]{
        if(!self)return;
        QString failure;
        QFile log(contentLog);
        if(log.open(QIODevice::ReadOnly) && log.size()>logOffset && log.seek(logOffset)) {
            const QString added=QString::fromUtf8(log.read(std::min<qint64>(log.size()-logOffset,1<<20)));
            const QRegularExpression failed(QStringLiteral("Failed installing AppID %1 \\(([^)]{1,120})\\)").arg(appId));
            for(auto it=failed.globalMatch(added);it.hasNext();)failure=it.next().captured(1);
        }
        if(!failure.isEmpty()) {
            qInfo().noquote()<<QStringLiteral("steam downloads: steam refused app=%1: %2").arg(appId,failure);
            const QString why=failure==QLatin1String("No subscription")
                ?QObject::tr("the Steam account signed in now does not own it")
                :failure;
            self->notify(QObject::tr("Download Management"),
                QObject::tr("Steam could not download %1: %2.").arg(title,why),QStringLiteral("tex_notification_info"));
            self->reloadSteamDownloads();
            return;
        }
        QString err;
        const auto now=scanSteamDownloads(self->steamRoot_,&err);
        if(!err.isEmpty())return;
        const auto it=std::find_if(now.cbegin(),now.cend(),[&](const SteamDownload& d){return d.appId==appId;});
        const bool moving=it!=now.cend() && (it->active || it->queued);
        bool installed=false;
        if(it==now.cend())for(const auto& g:scanSteam(self->steamRoot_).games)if(g.appId==appId){installed=true;break;}
        qInfo().noquote()<<QStringLiteral("steam downloads: after %1 app=%2 state=%3")
            .arg(resume?QStringLiteral("resume"):QStringLiteral("start"),appId,
                 it==now.cend()?(installed?QStringLiteral("installed"):QStringLiteral("absent")):it->state);
        if(!moving && !installed)
            self->notify(QObject::tr("Download Management"),
                QObject::tr("Steam has not started %1 yet. It may be waiting on a question in the Steam window.").arg(title),
                QStringLiteral("tex_notification_info"));
        self->reloadSteamDownloads();
    });
}
void Shell::runSteamClientAction(const QString& consoleCommand,const QString& appId,const QString& title,const QString& toastText,int refreshDelayMs) {
    bool numeric=false;appId.toULongLong(&numeric);
    const QString exe=steamRoot_.isEmpty()?QString{}:QDir(steamRoot_).filePath(QStringLiteral("steam.exe"));
    if(!numeric || consoleCommand.isEmpty() || exe.isEmpty() || !QFileInfo(exe).isFile()) {
        showMessage(title,QObject::tr("Steam is not installed, so this action cannot be run."),MessageKind::Page);
        emit changed();
        return;
    }
    const bool started=QProcess::startDetached(exe,{consoleCommand,appId});
    qInfo().noquote()<<QStringLiteral("steam: client command %1 app=%2 started=%3").arg(consoleCommand,appId).arg(started);
    if(!started) {
        showMessage(title,QObject::tr("Steam could not be asked to run %1.").arg(consoleCommand),MessageKind::Page);
        emit changed();
        return;
    }
    if(steamHideActive())armSteamSweep(15000);
    else QTimer::singleShot(2500,this,[this]{if(!titleRunning())emit foregroundRequested(QStringLiteral("Steam opened its window"));});
    if(!toastText.isEmpty())notify(title,toastText,QStringLiteral("tex_notification_info"));
    QTimer::singleShot(3000,this,[this]{reloadSteamDownloads();});
    if(refreshDelayMs>0)QTimer::singleShot(refreshDelayMs,this,&Shell::refreshContent);
}
void Shell::reloadSteamDownloads() {
    if(pages_.isEmpty() || !pages_.last().downloads)return;
    const QString title=pages_.last().title;
    const QString selected=pages_.last().entries.isEmpty()?QString{}
        :pages_.last().entries[std::clamp(pages_.last().selection,0,int(pages_.last().entries.size())-1)].id;
    QString error;
    auto rows=steamDownloadRows(error,pages_.last().seerrDownloads);
    // A refresh replaces the page's rows with the fresh scan, never appends to them, so repeated F5
    // presses cannot grow the list. A queue that emptied meanwhile closes the page and says so rather
    // than leaving rows that no longer describe anything.
    if(!error.isEmpty() || rows.isEmpty()) {
        pages_.removeLast();
        if(error.isEmpty())showMessage(assets_.text("explore_plugin_full","msg_no_download_content",QObject::tr("There are no downloads.")),MessageKind::Inline);
        else showMessage(title,error,MessageKind::Page);
        qInfo().noquote()<<"steam downloads: refresh emptied the page"
            <<(error.isEmpty()?QStringLiteral("(nothing is downloading)"):QStringLiteral("(error: ")+error+QStringLiteral(")"));
        emit changed();
        return;
    }
    auto& page=pages_.last();
    page.entries=std::move(rows);
    page.selection=0;
    for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==selected){page.selection=i;break;}
    qInfo().noquote()<<QStringLiteral("steam downloads: page refreshed to %1 row(s), selection %2")
        .arg(page.entries.size()).arg(page.selection);
    emit changed();
}
void Shell::pollSteamDownloadsBackground() {
    if(steamRoot_.isEmpty())return;
    QString err;
    const QVector<SteamDownload> current=scanSteamDownloads(steamRoot_,&err);
    if(!err.isEmpty())return;
    QHash<QString,SteamDownload> nextMap;
    for(const auto& dl:current)nextMap.insert(dl.appId,dl);

    bool needRefresh=false;
    if(watchedSteamDownloadsSeeded_) {
        for(auto it=watchedSteamDownloads_.cbegin();it!=watchedSteamDownloads_.cend();++it) {
            const SteamDownload& prev=it.value();
            if((prev.active || prev.queued) && !nextMap.contains(prev.appId)) {
                const auto scan=scanSteam(steamRoot_);
                for(const auto& g:scan.games) {
                    if(g.appId==prev.appId) {
                        notify(QObject::tr("Download Complete"),
                               QObject::tr("%1 is ready to play.").arg(g.title.isEmpty()?prev.title:g.title),
                               QStringLiteral("tex_notification_info"));
                        needRefresh=true;
                        break;
                    }
                }
            }
        }
    }
    const bool changedSet=(watchedSteamDownloads_.size()!=nextMap.size()) || !watchedSteamDownloads_.isEmpty() || !nextMap.isEmpty();
    watchedSteamDownloads_=nextMap;
    watchedSteamDownloadsSeeded_=true;

    bool touchedUi=false;
    const auto updateEntry=[&](Entry& e) {
        if(e.id==QLatin1String("steam-downloads")) {
            const int activeCount=int(watchedSteamDownloads_.size());
            const QString wanted=activeCount>0?QObject::tr("%1 active or queued").arg(activeCount):QObject::tr("Steam and SteamCMD download queue");
            if(e.detail!=wanted){e.detail=wanted;touchedUi=true;}
            return;
        }
        if(!e.id.startsWith(QLatin1String("steam:")))return;
        const QString appId=e.value;
        if(watchedSteamDownloads_.contains(appId)) {
            // A running, paused or queued transfer shows the same console-worded status as its Download Management row
            // ("43% Downloading..."); a title that only has an update pending takes the state model's line.
            const SteamDownload& transfer=watchedSteamDownloads_[appId];
            const QString dlText=(transfer.active || transfer.paused || transfer.queued)
                ?ps3DownloadStatus(assets_,transfer):steamTitleRowDetail(appId,collectionLabel(appId));
            if(!dlText.isEmpty() && e.detail!=dlText){e.detail=dlText;touchedUi=true;}
        }
    };
    if(changedSet) {
        for(auto& cat:categories_)if(cat.id==QLatin1String("game"))for(auto& e:cat.entries)updateEntry(e);
        for(auto& page:pages_)for(auto& e:page.entries)updateEntry(e);
    }
    if(needRefresh)refreshContent();
    else if(touchedUi)emit changed();
}
void Shell::openSteamStoreItemPage(const QString& appId,const QString& fallbackTitle,const QString& fallbackPrice) {
    if(appId.isEmpty() || pages_.size()>=32)return;
    const StoreItem itemData=storeItemsById_.value(appId);
    const QString title=itemData.title.isEmpty()?fallbackTitle:itemData.title;
    const QString price=SteamStore::priceText(itemData).isEmpty()?fallbackPrice:SteamStore::priceText(itemData);
    bool isInstalled=false;
    for(const auto& g:steamInstalled_.games)if(g.appId==appId){isInstalled=true;break;}
    bool isOwned=isInstalled;
    for(const auto& g:ownedGames_)if(g.appId==appId){isOwned=true;break;}

    Page page;page.title=title;
    if(isInstalled) {
        auto start=item("store-launch:"+appId,QObject::tr("Start Game"),"game_tex_default_ps3","explore_plugin_full",
                        Action::LaunchSteam,appId);
        start.detail=QObject::tr("Installed on this PC");
        page.entries.push_back(std::move(start));
    }
    {
        auto inst=item("store-install:"+appId,isInstalled?QObject::tr("Reinstall / Verify in Steam"):QObject::tr("Install Game"),
                       "tex_dl_dst_game","explore_category_network",Action::InstallSteam,appId);
        inst.detail=steamCmdReady()
            ?QObject::tr("Download and install with SteamCMD")
            :(price.isEmpty()?QObject::tr("Ask the Steam client to install"):QObject::tr("Steam client (%1)").arg(price));
        page.entries.push_back(std::move(inst));
    }
    {
        auto client=item("store-client:"+appId,QObject::tr("Open Store Page in Steam"),"item_tex_ps_store","explore_plugin_full",
                         Action::OpenUrl,QStringLiteral("steam://store/%1").arg(appId));
        client.detail=QObject::tr("Buy, wishlist or view screenshots in the Steam client");
        client.artwork=serviceIcons::steam(steamRoot_);client.iconSized=true;
        page.entries.push_back(std::move(client));
    }
    {
        const QString webUrl=SteamOwned::storeUrl(appId);
        auto web=item("store-web:"+appId,QObject::tr("Open Store Page in Browser"),"tex_browser","explore_category_network",
                      Action::OpenUrl,webUrl);
        web.detail=webUrl;
        page.entries.push_back(std::move(web));
    }
    {
        QStringList infoRows;
        if(!price.isEmpty())infoRows<<QObject::tr("Price: %1").arg(price);
        if(itemData.discounted && itemData.discountPercent>0)
            infoRows<<QObject::tr("Discount: -%1%").arg(itemData.discountPercent);
        infoRows<<QObject::tr("Status: %1").arg(isInstalled?QObject::tr("Installed"):isOwned?QObject::tr("In Steam Library"):QObject::tr("Store Title"));
        infoRows<<QObject::tr("Platform: %1").arg(itemData.windows?QObject::tr("Windows"):assets_.text("explore_plugin_full","msg_others",QObject::tr("Other")));
        infoRows<<QObject::tr("Steam App ID: %1").arg(appId);
        auto details=item("store-info:"+appId,QObject::tr("Game Details"),"item_tex_plain_folder","explore_plugin_full",
                          Action::Information,title+QStringLiteral("\n\n")+infoRows.join('\n'));
        details.detail=price.isEmpty()?QObject::tr("App ID %1").arg(appId):price;
        page.entries.push_back(std::move(details));
    }
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::applySteamOverlayAndRebuild() {
    collections_=mergeSteamCollectionsWithOverlay(baseCollections_,steamOverlay_);
    for(auto& cat:categories_) {
        if(cat.id!=QLatin1String("game"))continue;
        for(auto& e:cat.entries) {
            if(e.id.startsWith(QLatin1String("steam:"))) {
                e.detail=steamTitleRowDetail(e.value,collectionLabel(e.value));
            } else if(e.id.startsWith(QLatin1String("custom:")) && e.action==Action::LaunchApp) {
                e.detail=collectionLabel(e.id);
            }
        }
    }
    for(auto& page:pages_) {
        for(auto& e:page.entries) {
            if(e.id.startsWith(QLatin1String("steam:"))) {
                const QString text=steamTitleRowDetail(e.value,collectionLabel(e.value));
                if(e.action==Action::LaunchSteam)e.detail=text.isEmpty()?QObject::tr("Installed"):text;
                else if(e.action==Action::InstallSteam)e.detail=text.isEmpty()?QObject::tr("Not installed"):text;
            } else if(e.id.startsWith(QLatin1String("custom:")) && e.action==Action::LaunchApp) {
                e.detail=collectionLabel(e.id);
            }
        }
    }
}
void Shell::sortGameEntries(int mode) {
    // mode: 0 = created asc (lastUpdated asc), 1 = created desc (lastUpdated desc),
    //       2 = updated asc (lastPlayed asc),  3 = updated desc (lastPlayed desc),
    //       4 = playtime desc,                 5 = size on disk desc,
    //       6 = title A-Z
    // The ordering rule itself is steam_sort.h (unit-tested); this builds each row's key from what the shell knows.
    QHash<QString,qint64> sizeMap,updatedMap;
    for(const auto& g:steamInstalled_.games) {
        sizeMap.insert(g.appId,g.sizeOnDisk);
        updatedMap.insert(g.appId,g.lastUpdated);
    }
    QHash<QString,int> ownedPlaytime;
    for(const auto& g:ownedGames_)ownedPlaytime.insert(g.appId,g.playtimeMinutes);
    const auto isSortableGame=[](const Entry& e) {
        return e.id.startsWith(QLatin1String("steam:")) || e.id.startsWith(QLatin1String("steam-shortcut:")) ||
               (e.id.startsWith(QLatin1String("custom:")) && e.action==Action::LaunchApp);
    };
    const auto keyFor=[&](const Entry& e)->SteamSortKey {
        SteamSortKey key;
        key.title=e.title;
        if(!e.id.startsWith(QLatin1String("steam:")))return key;   // shortcuts and imported games have no Steam metrics
        const QString appId=e.value;
        key.lastUpdated=updatedMap.value(appId,0);
        key.lastPlayed=steamActivity_.value(appId).lastPlayed;
        key.playtimeMinutes=std::max(steamActivity_.value(appId).playtimeMinutes,ownedPlaytime.value(appId,0));
        key.sizeOnDisk=sizeMap.value(appId,0);
        return key;
    };
    const auto cmp=[&](const Entry& a,const Entry& b)->bool {return steamSortLess(mode,keyFor(a),keyFor(b));};
    if(!pages_.isEmpty()) {
        auto& page=pages_.last();
        if(page.entries.size()<2)return;
        const QString selected=page.entries.value(page.selection).id;
        std::stable_sort(page.entries.begin(),page.entries.end(),cmp);
        for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==selected){page.selection=i;break;}
        return;
    }
    auto& cat=categories_[category_];
    if(cat.id!=QLatin1String("game") || cat.entries.size()<2)return;
    const QString selected=cat.entries.value(selections_[category_]).id;
    int endGame=0;
    while(endGame<cat.entries.size() && isSortableGame(cat.entries[endGame]))++endGame;
    if(endGame>1)std::stable_sort(cat.entries.begin(),cat.entries.begin()+endGame,cmp);
    for(int i=0;i<cat.entries.size();++i)if(cat.entries[i].id==selected){selections_[category_]=i;break;}
}
void Shell::refreshContent() {
    if(contentScanning_){contentRefreshPending_=true;return;}
    contentScanning_=true;
    struct Result { SteamInstallation steam; QVector<ContentApp> apps; QHash<QString,QImage> art; QHash<QString,QString> rawgPaths; QHash<QString,QString> importedPaths; QHash<QString,QString> importedHeroPaths; QHash<QString,QString> customPic1Paths; QHash<QString,QString> customAudioPaths; QSet<QString> fetchable; QSet<QString> logoIds; QStringList logoWanted; QString error; SteamAccountSnapshot account; };
    auto* watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher]{
        auto result=watcher->result();watcher->deleteLater();contentScanning_=false;
        steamRoot_=result.steam.root;
        steamInstalled_=result.steam;
        if(steamBackgroundStartPending_)QTimer::singleShot(0,this,[this]{startSteamClientInBackground();});
        rawgArtworkPaths_=result.rawgPaths;
        importedArtPaths_=result.importedPaths;importedHeroPaths_=result.importedHeroPaths;fetchableApps_=result.fetchable;
        // Everything that follows the signed-in account (play records, family, collections, the keyless library,
        // steamId_ itself) is replaced as one unit; an account change drops the previous account's lists first.
        applySteamAccountSnapshot(std::move(result.account));
        if(!result.error.isEmpty()){showMessage("App Library",result.error,MessageKind::Page);result.apps=contentApps_;}
        contentApps_=result.apps;
        for(int c=0;c<categories_.size();++c) {
            auto& category=categories_[c];
            const auto selected=category.entries.isEmpty()?QString{}:category.entries[selections_[c]].id;
            category.entries.erase(std::remove_if(category.entries.begin(),category.entries.end(),[](const Entry& e){
                return e.id.startsWith("steam:") || e.id.startsWith("steam-shortcut:") || e.id.startsWith("steam-folder-") || e.id.startsWith("steam-store") || e.id.startsWith("steam-hub") || e.id.startsWith("custom:") || e.id.startsWith("jellyfin-music:") || e.id=="jellyfin-setup" || e.id=="seerr-home" || e.id=="seerr-downloads";
            }),category.entries.end());
            QVector<Entry> providers,installed,steam;
            QVector<Entry> trailing;   // rows that go after the column's own (Music > Jellyfin Music, under Spotify)
            std::optional<Entry> seerrRow;   // TV/Video Services: placed right after the Jellyfin row
            if(category.id=="tv" && qEnvironmentVariable("XMB_NO_SETUP_ROWS")!=QLatin1String("1")) {
                auto e=item("seerr-home",tr("Seerr"),"tex_video","explore_plugin_full",Action::Seerr,"open");
                e.artwork=serviceIcons::seerr();e.iconSized=!e.artwork.isNull();
                e.detail=tr("Find and request movies and TV shows through Seerr");
                seerrRow=std::move(e);
            }
            // TV/Video Services with no Jellyfin registered: a row that says Jellyfin exists and sets it up, so a
            // fresh install does not need a hand-edited apps.json (jellyfin_setup_shell.cpp). It goes where the
            // registered Jellyfin app's row goes and is gone once one is registered.
            if(category.id=="tv" && !jellyfinSetup::hasJellyfinApp(result.apps) && qEnvironmentVariable("XMB_NO_SETUP_ROWS")!=QLatin1String("1")) {
                auto e=item("jellyfin-setup","Jellyfin","tex_video","explore_plugin_full",Action::JellyfinSetup);
                e.detail=QObject::tr("Set up your Jellyfin server");
                e.artwork=serviceIcons::jellyfin();e.iconSized=true;
                providers.push_back(std::move(e));
            }
            if(category.id=="game") {
                // Installed titles lead the column as ICON0 tiles that launch directly, the way a real PS3
                // lists its installed games at the top of Game (user direction 2026-11-02; the RPCS3 corpus has
                // only one installed title, Corrupted Data, so it cannot show the order). Then Steam Store and
                // one All Games folder carrying the whole library (collections, Not Installed).
                const QSet<QString> hiddenIds=steamHiddenAppIds(baseCollections_);   // Steam's own hidden games stay out of the column (R-L5)
                for(const auto& game:result.steam.games) {
                    if(hiddenIds.contains(game.appId))continue;
                    auto e=item("steam:"+game.appId,game.title,"game_tex_default_ps3","explore_plugin_full",
                        Action::LaunchSteam,game.appId);
                    e.artwork=result.art.value("steam:"+game.appId);e.gameTile=true;
                    e.logoArt=result.logoIds.contains(e.id);
                    e.rawgArtworkVisible=!e.logoArt && result.rawgPaths.contains(e.id);
                    // The row's line under the title carries only the collection label (owner direction 2026-11-23): no
                    // last-played date and no play time. Steam's recorded activity still orders the column and is still
                    // shown in the game's Triangle panel ("Open in Steam Library").
                    e.detail=steamTitleRowDetail(game.appId,collectionLabel(game.appId));installed.push_back(std::move(e));
                }
                // The account's non-Steam shortcuts (steam_shortcuts.h) are game rows like the installed ones and are
                // ordered with them; they are never part of the owned-games numbers. They launch through Steam.
                for(const auto& shortcut:steamShortcuts_) {
                    auto e=item(shortcut.rowId(),shortcut.displayName(),"game_tex_default_ps3","explore_plugin_full",
                        Action::LaunchSteam,shortcut.gameId());
                    e.artwork=result.art.value(e.id);e.gameTile=true;e.logoArt=result.logoIds.contains(e.id);
                    e.detail=QObject::tr("Non-Steam");
                    installed.push_back(std::move(e));
                }
                // Most recently played first, as a console lists its recent titles; never-played keep Steam's order.
                const auto playedAt=[this](const Entry& e)->qint64 {
                    if(e.id.startsWith(QLatin1String("steam-shortcut:"))) {
                        const SteamShortcut* shortcut=steamShortcutByGameId(steamShortcuts_,e.value);
                        return shortcut?qint64(shortcut->lastPlayTime):0;
                    }
                    return steamActivity_.value(e.value).lastPlayed;
                };
                std::stable_sort(installed.begin(),installed.end(),[&playedAt](const Entry& a,const Entry& b){
                    return playedAt(a)>playedAt(b);
                });
                {
                    // One folded Steam hub instead of two separate rows: Store and All Games live inside it.
                    auto e=item("steam-hub",QObject::tr("Steam"),"item_tex_plain_folder","explore_plugin_full",
                        Action::SteamHub,QString());
                    const int steamTitles=steamTitleCount();
                    e.detail=steamTitles>0?(ownedFromKeyless_?QObject::tr("%1 from this PC's Steam data").arg(steamTitles):QObject::tr("%1 owned").arg(steamTitles)):QObject::tr("Store and library");
                    e.artwork=serviceIcons::steam(steamRoot_);e.iconSized=true;steam.push_back(std::move(e));
                }
            }
            if(category.id=="music") {
                int firstServer=0;
                for(const auto& app:contentApps_)if(app.kind=="jellyfin") {
                    auto e=item("jellyfin-music:"+app.id,firstServer++==0?QObject::tr("Jellyfin Music"):QObject::tr("%1 Music").arg(app.title),
                        "item_tex_plain_folder","explore_plugin_full",Action::JellyfinMusicApp,app.id);
                    e.artwork=serviceIcons::jellyfin();e.iconSized=true;e.source="native";
                    trailing.push_back(std::move(e));
                }
            }
            for(const auto& app:contentApps_)if(app.category==category.id) {
                // A registered game that is also one of the account's non-Steam shortcuts (same executable) is already
                // in the column as the shortcut's row; listing it again showed every such game twice.
                if(app.kind=="game" && !app.executable.isEmpty()) {
                    const QString appExe=QDir::cleanPath(app.executable).toLower();
                    const bool shortcutted=std::any_of(steamShortcuts_.cbegin(),steamShortcuts_.cend(),[&](const SteamShortcut& s){
                        return QDir::cleanPath(s.exePath()).toLower()==appExe;
                    });
                    if(shortcutted)continue;
                }
                auto e=item("custom:"+app.id,app.title,app.kind=="game"?"game_tex_default_ps3":"tex_video","explore_plugin_full",
                    app.kind=="game"?Action::LaunchApp:app.kind=="jellyfin"?Action::JellyfinApp:Action::OpenUrl,app.kind=="web"?app.url:app.id);
                // The separator is the console's U+00B7. It was double-encoded here (U+00C2 U+00B7, rendered
                // as two glyphs) until this fix; the source stays ASCII, the code point is built explicitly.
                e.detail=app.kind=="game"?collectionLabel(QStringLiteral("custom:")+app.id):app.kind=="jellyfin"?QStringLiteral("Jellyfin"):QStringLiteral("Service app ")+QChar(0x00B7)+QStringLiteral(" Opens in your browser");
                e.artwork=result.art.value("custom:"+app.id);e.gameTile=app.kind=="game";e.logoArt=e.gameTile && result.logoIds.contains(e.id);
                // Jellyfin's row wears Jellyfin's mark unless the user gave the app its own picture.
                // A web app wears its site's own icon once fetched (cached per site under the data folder).
                if(app.kind=="web" && e.artwork.isNull()) {
                    const QUrl site(app.url);
                    // Spotify's web player wears the installed Spotify client's own icon (the site only declares 48 px).
                    if(site.host().endsWith(QLatin1String("spotify.com"))){e.artwork=serviceIcons::spotify();e.iconSized=true;}
                    else if(!serviceIcons::siteIcon(site).isNull()){e.artwork=serviceIcons::siteIcon(site);e.iconSized=true;}
                    else if(!diagnostics::safeMode())serviceIcons::loadSiteIcon(dlnaNetwork_,site,QDir(dataDirectory_).filePath("cache/site-icons"),[this]{
                        for(auto& column:categories_)for(auto& row:column.entries)
                            if(row.action==Action::OpenUrl && row.artwork.isNull() && !serviceIcons::siteIcon(QUrl(row.value)).isNull()) {
                                row.artwork=serviceIcons::siteIcon(QUrl(row.value));row.iconSized=true;
                            }
                        emit changed();
                    });
                }
                if(app.kind=="jellyfin" && e.artwork.isNull()) {
                    e.artwork=serviceIcons::jellyfin();e.iconSized=true;
                    // The server's own icon, once: cached under the data folder, then fetched from the server.
                    if(!diagnostics::safeMode())serviceIcons::loadJellyfin(dlnaNetwork_,QUrl(app.url),QDir(dataDirectory_).filePath("jellyfin/server-icon.png"),[this]{
                        for(auto& column:categories_)for(auto& row:column.entries)
                            if(row.action==Action::JellyfinApp && row.iconSized)row.artwork=serviceIcons::jellyfin();
                        emit changed();
                    });
                }
                providers.push_back(std::move(e));
                providers.last().backgroundPath=result.customPic1Paths.value(QStringLiteral("custom:")+app.id);
                providers.last().previewAudioPath=result.customAudioPaths.value(QStringLiteral("custom:")+app.id);
                providers.last().rawgArtworkVisible=!providers.last().logoArt && result.rawgPaths.contains(QStringLiteral("custom:")+app.id);
            }
            if(seerrRow) {
                // Seerr sits next to Jellyfin, not after the column's own rows: after the last Jellyfin row when
                // there is one (the setup row or a registered Jellyfin app), otherwise at the end of the providers.
                int at=providers.size();
                for(int i=providers.size()-1;i>=0;--i)
                    if(providers[i].id==QLatin1String("jellyfin-setup") || providers[i].action==Action::JellyfinApp){at=i+1;break;}
                providers.insert(at,std::move(*seerrRow));
            }
            category.entries=installed+providers+steam+category.entries+trailing;
            // Network: once Seerr is set up its requests get their own row right under Download Management, which stays
            // the game queue. Without Seerr the column is the firmware's.
            if(category.id=="network" && qEnvironmentVariable("XMB_NO_SETUP_ROWS")!=QLatin1String("1")) {
                const auto seerr=seerrConfig::load(dataDirectory_);
                if(!seerr.server.trimmed().isEmpty() && !seerr.apiKey.isEmpty()) {
                    int at=int(category.entries.size());
                    for(int i=0;i<category.entries.size();++i)if(category.entries[i].id==QLatin1String("downloads")){at=i+1;break;}
                    auto e=item("seerr-downloads",tr("Seerr Downloads"),"tex_dl_manage","explore_category_network",
                        Action::SteamDownloads,QStringLiteral("seerr"));
                    e.detail=tr("Movie and TV requests downloading through Seerr");
                    category.entries.insert(at,std::move(e));
                }
            }
            if(category.id=="game") {
                // Reconcile the Pending Installers row with live artifacts so a
                // same-session job completion or recovery-manifest discovery adds
                // it (and a fully consumed registry drops it) without a restart.
                // Remove any stale copy first to avoid a duplicate, then insert it
                // between Download Games and Manage, matching the direct Game placement.
                category.entries.erase(std::remove_if(category.entries.begin(),category.entries.end(),
                    [](const Entry& e){return e.id==QStringLiteral("game:pending-installers");}),category.entries.end());
                if(pendingInstallerArtifactsAvailable(QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json")), configuredGameLibraryRoots())) {
                    auto pend=item(QStringLiteral("game:pending-installers"),QObject::tr("Pending Installers"),QStringLiteral("item_tex_plain_folder"),QStringLiteral("explore_plugin_full"),Action::PendingInstallers);
                    const auto manage=std::find_if(category.entries.cbegin(),category.entries.cend(),[](const Entry& e){return e.id==QStringLiteral("game:manage-hub");});
                    category.entries.insert(manage==category.entries.cend()?category.entries.end():manage,std::move(pend));
                }
            }
            selections_[c]=0;
            for(int i=0;i<category.entries.size();++i)if(category.entries[i].id==selected){selections_[c]=i;break;}
            // The first time the Game column is built it opens on its first row, whatever the placeholder list's first row
            // was (restoring that id put the focus on "Game Data Utility" once the Vita row went away, which also broke the
            // gate's "DOWN x index from row 0" navigation). Later rebuilds keep the focused row by id, above.
            if(!contentLoaded_ && category.id=="game")selections_[c]=0;
            // The same for TV/Video Services while Jellyfin is not set up: the column opens on its Jellyfin row, not
            // on the placeholder under it, so the way in is the first thing Cross reaches. A registered Jellyfin app
            // keeps the existing behaviour.
            if(!contentLoaded_ && category.id=="tv" && !category.entries.isEmpty() && category.entries.first().id=="jellyfin-setup")selections_[c]=0;
            // Never rest the selection on a section heading: skip forward to the first real row.
            while(selections_[c]<category.entries.size() && category.entries[selections_[c]].sectionHeader)++selections_[c];
            selections_[c]=std::min(selections_[c],int(category.entries.size())-1);
        }
        refreshJellyfinMusicRow();
        contentLoaded_=true;
        probeHddContent();
        QVector<QPair<QString,QString>> rawgTargets;
        QSet<QString> liveRawgIds;
        for(const auto& game:result.steam.games) {
            const QString id=QStringLiteral("steam:")+game.appId;
            rawgTargets.push_back({id,game.title});liveRawgIds.insert(id);
        }
        for(const auto& app:contentApps_)if(app.kind==QStringLiteral("game")) {
            const QString id=QStringLiteral("custom:")+app.id;
            rawgTargets.push_back({id,app.title});liveRawgIds.insert(id);
        }
        for(auto it=rawgArtworkPaths_.begin();it!=rawgArtworkPaths_.end();)
            if(!liveRawgIds.contains(it.key()))it=rawgArtworkPaths_.erase(it);else ++it;
        if(!diagnostics::safeMode())rawgArtwork_->refresh(rawgTargets);   // D6: safe mode fetches no artwork
        // Imported games without real art (none, or the manager's generated card) get a key-free Steam store
        // match; cached matches are delivered from disk, and the network is touched only for unknown titles.
        QVector<QPair<QString,QString>> importedTargets;
        for(const auto& app:contentApps_)
            if(app.kind==QStringLiteral("game") && fetchableApps_.contains(app.id) && !rawgArtworkPaths_.contains(QStringLiteral("custom:")+app.id))
                importedTargets.push_back({QStringLiteral("custom:")+app.id,app.title});
        if(!diagnostics::safeMode())importedArt_->refresh(importedTargets);
        if(stageOwnedForRefresh() && !diagnostics::safeMode())refreshOwnedGames();
        QStringList missingArt;
        for(const auto& category:categories_)for(const auto& e:category.entries)
            if(e.id.startsWith("steam:") && e.artwork.isNull())missingArt.push_back(e.value);
        if(qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())steamArtwork_->refresh(missingArt);
        // PS3 look: titles with no logo on disk ask the CDN for one (cached, memoised on a 404, never retried in a loop).
        if(!result.logoWanted.isEmpty() && qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())steamArtwork_->requestLogos(result.logoWanted);
        qInfo()<<"content: Steam installed"<<result.steam.games.size()<<"imported apps"<<contentApps_.size()<<"warnings"<<result.steam.warnings.size();
        // Verification hook: dump the rebuilt catalogue so scripted runs can be checked without
        // reading pixels (XMB_DUMP_ENTRIES=<json file>).
        if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
            QJsonArray categories;
            for(const auto& category:categories_) {
                QJsonArray entries;
                for(const auto& e:category.entries) {
                    // `container`/`texture` travel with every row: the row-art pass's binding (Game rows from
                    // category_game.xml's icon_rsc, media rows from their column's RCO) is then checkable from
                    // this dump instead of from pixels.
                    QJsonObject row{{"id",e.id},{"title",e.title},{"detail",e.detail},
                        {"action",int(e.action)},{"value",e.value},{"hasArtwork",!e.artwork.isNull()},
                        {"container",e.container},{"texture",e.texture}};
                    if(e.iconSized)row.insert("iconSized",true);
                    if(e.logoArt)row.insert("logoArt",true);
                    // Only generated rows carry an origin, so the dump stays quiet about the rest.
                    if(!e.source.isEmpty())row.insert("source",e.source);
                    entries.push_back(row);
                }
                categories.push_back(QJsonObject{{"id",category.id},{"entries",entries},{"count",entries.size()}});
            }
            QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES"));
            const auto bytes=QJsonDocument(QJsonObject{{"categories",categories},{"owned",ownedGames_.size()},
                {"collections",collections_.size()},{"installedSteam",result.steam.games.size()},{"steamShortcuts",steamShortcuts_.size()},
                {"steamId",steamId_},{"steamPersona",steamPersona_},{"ownedSource",ownedGames_.isEmpty()?QStringLiteral("none"):ownedFromKeyless_?QStringLiteral("keyless"):QStringLiteral("valve")},
                {"hiddenOwned",[this]{const auto hidden=steamHiddenAppIds(baseCollections_);int n=0;for(const auto& game:ownedGames_)if(hidden.contains(game.appId))++n;return n;}()},
                {"hiddenInstalled",[this]{const auto hidden=steamHiddenAppIds(baseCollections_);int n=0;for(const auto& game:steamInstalled_.games)if(hidden.contains(game.appId))++n;return n;}()},
                {"ownedIds",[this]{QJsonArray ids;for(const auto& game:ownedGames_)ids.push_back(game.appId);return ids;}()},
                {"allTitles",[this]{QJsonArray rows;for(const auto& row:steamFolderEntries(QStringLiteral("all-titles")))rows.push_back(QJsonObject{{"id",row.id},{"title",row.title},{"detail",row.detail}});return rows;}()},
                {"collectionNames",[this]{QJsonArray names;for(const auto& c:collections_)names.push_back(c.name);return names;}()},
                {"activityIds",[this]{QStringList ids=steamActivity_.keys();ids.sort();return QJsonArray::fromStringList(ids);}()},
                {"importedApps",contentApps_.size()}}).toJson();
            if(file.open(QIODevice::WriteOnly))file.write(bytes);
        }
        emit changed();
        // The Steam account changed (steamLibraryAccountChanged): this pass already read the new account's installs,
        // play records and family and asked Valve for its owned list (stageOwnedForRefresh above). A queued rescan
        // means this pass may already be out of date, so the notice waits for the last one.
        if(!steamRefreshNotice_.isEmpty() && !contentRefreshPending_) {
            notify(QObject::tr("Steam"),QObject::tr("Library refreshed for %1").arg(steamRefreshNotice_));
            steamRefreshNotice_.clear();
        }
        if(contentRefreshPending_){contentRefreshPending_=false;QTimer::singleShot(0,this,&Shell::refreshContent);}
    });
    const QString data=dataDirectory_;
    // App ids whose row artwork may come from a user override; captured for the worker.
    QStringList ownedIds;
    ownedIds.reserve(ownedGames_.size());
    for(const auto& game:ownedGames_)ownedIds.push_back(game.appId);
    watcher->setFuture(QtConcurrent::run([data,ownedIds]{
        Result result;result.steam=scanSteam();
        result.account=loadSteamAccountSnapshot(result.steam,data);
        ContentRegistry::load(QDir(data).filePath("apps.json"),result.apps,result.error);
        const auto read=[&](const QString& key,const QString& path){
            if(path.isEmpty() || result.art.size()>=128 || result.art.contains(key))return;
            QImageReader reader(path);reader.setDecideFormatFromContent(true);reader.setAutoTransform(true);
            const auto size=reader.size();if(!size.isValid() || size.width()>16384 || size.height()>16384)return;
            reader.setScaledSize(size.scaled(512,288,Qt::KeepAspectRatio));
            const auto image=reader.read();if(!image.isNull())result.art.insert(key,image);
        };
        const QString cache=QDir(data).filePath("cache/steam");
        const QString rawgCache=QDir(data).filePath("cache");
        for(const auto& game:result.steam.games) {
            // A user override wins over the cached header and the manifest icon.
            const QString override=steamArtworkOverride(data,game.appId).row;
            if(!override.isEmpty() && qEnvironmentVariableIsSet("XMB_STEAM_ARTWORK_LOG"))qInfo().noquote()<<"artwork override"<<game.appId<<override;
            const QString rowId=QStringLiteral("steam:")+game.appId;
            const QString rawg=RawgArtwork::cachedArtwork(rawgCache,rowId,game.title);
            if(override.isEmpty() && !rawg.isEmpty())result.rawgPaths.insert(rowId,rawg);
            // PS3 look: the title's transparent logo wins over the boxed header and RAWG cover, but never over a user override.
            if(override.isEmpty() && logoTiles::enabled()) {
                const QImage logo=steamLogoFor(result.steam.root,cache,game.appId);
                if(!logo.isNull() && (result.art.size()<128 || result.art.contains(rowId))) {
                    result.art.insert(rowId,logo);result.logoIds.insert(rowId);continue;
                }
                result.logoWanted.push_back(game.appId);
            }
            read(rowId,!override.isEmpty()?override:!rawg.isEmpty()?rawg:(game.artwork.isEmpty()?SteamArtwork::cachePath(cache,game.appId):game.artwork));
        }
        // Non-Steam shortcuts: the grid folder's logo, wide capsule, portrait, hero or icon, then the shortcut's own icon.
        for(const auto& shortcut:result.account.shortcuts) {
            const QString rowId=shortcut.rowId();
            const auto grid=steamShortcutGridArtwork(result.steam.root,result.account.steamId,shortcut);
            if(logoTiles::enabled() && !grid.logo.isEmpty()) {
                const QImage logo=logoTiles::loadLogo(grid.logo);
                if(!logo.isNull() && (result.art.size()<128 || result.art.contains(rowId))){result.art.insert(rowId,logo);result.logoIds.insert(rowId);continue;}
            }
            for(const QString& path:{grid.wide,grid.portrait,grid.hero,grid.icon,shortcut.icon}) {
                if(path.isEmpty())continue;
                read(rowId,path);
                if(result.art.contains(rowId))break;
            }
        }
        for(const auto& appId:ownedIds) {
            const QString override=steamArtworkOverride(data,appId).row;
            if(!override.isEmpty())read("steam:"+appId,override);
            if(!override.isEmpty() && qEnvironmentVariableIsSet("XMB_STEAM_ARTWORK_LOG"))qInfo().noquote()<<"artwork override"<<appId<<override;
        }
        for(const auto& app:result.apps)if(app.kind==QStringLiteral("game")) {
            // Source order for an imported game's art: real art in the manifest (the user's own) > RAWG (key set) >
            // the Steam store match (key-free, cached) > the manager's generated card > the default icon. The
            // manager writes a generated 512x288 card when an import found no art, so a card is not "real art".
            const QString rowId=QStringLiteral("custom:")+app.id;
            const QString exeDir=app.executable.isEmpty()?QString{}:QFileInfo(app.executable).absolutePath();
            if(!exeDir.isEmpty()) {
                const QString pic1=QDir(exeDir).filePath(QStringLiteral("PIC1.PNG"));
                if(QFileInfo(pic1).isFile())result.customPic1Paths.insert(rowId,pic1);
                if(const QString snd=findPreviewAudio(exeDir);!snd.isEmpty())result.customAudioPaths.insert(rowId,snd);
            }
            QImage manifest;
            if(!app.artwork.isEmpty()) {
                QImageReader reader(app.artwork);reader.setDecideFormatFromContent(true);reader.setAutoTransform(true);
                const auto size=reader.size();
                if(size.isValid() && size.width()<=16384 && size.height()<=16384) {
                    reader.setScaledSize(size.scaled(512,288,Qt::KeepAspectRatio));manifest=reader.read();
                }
            }
            const bool realManifest=!manifest.isNull() && !importedArt::isGeneratedPlaceholder(manifest);
            if(realManifest) {
                if(result.art.size()<128 && !result.art.contains(rowId))result.art.insert(rowId,manifest);
                continue;
            }
            result.fetchable.insert(app.id);
            const QString rawg=RawgArtwork::cachedArtwork(rawgCache,rowId,app.title);
            const QString steamHeader=importedArt::cachedHeader(rawgCache,app.title);
            if(!rawg.isEmpty()) {
                result.rawgPaths.insert(rowId,rawg);read(rowId,rawg);
            } else if(!steamHeader.isEmpty()) {
                result.importedPaths.insert(rowId,steamHeader);
                const QString hero=importedArt::cachedHero(rawgCache,app.title);
                if(!hero.isEmpty())result.importedHeroPaths.insert(rowId,hero);
                read(rowId,steamHeader);
            }
            if(logoTiles::enabled()) {
                const QImage logo=logoTiles::loadLogo(importedArt::cachedLogo(rawgCache,app.title));
                if(!logo.isNull() && (result.art.size()<128 || result.art.contains(rowId))){result.art.insert(rowId,logo);result.logoIds.insert(rowId);continue;}
            }
            if(!result.art.contains(rowId) && !manifest.isNull() && result.art.size()<128)result.art.insert(rowId,manifest);
        }
        for(const auto& app:result.apps)if(app.kind!=QStringLiteral("game"))read(QStringLiteral("custom:")+app.id,app.artwork);
        return result;
    }));
}
void Shell::importApps(const QString& file) {
    if(file.isEmpty())return;
    QString error;
    if(!ContentRegistry::importFile(file,QDir(dataDirectory_).filePath("apps.json"),error))showMessage("Import Games and Apps",error,MessageKind::Page);
    else refreshContent();
    emit changed();
}
void Shell::refreshDiscordFriends(bool showErrors,bool force) {
    if(friendsRefreshing_ && !force)return;
    if(!discordFriends_.signedIn()) {
        if(showErrors) {
            if(kioskMode()) {
                showMessage(tr("Discord Friends"),
                    tr("Signing in to Discord opens a web browser and needs a keyboard and mouse once.\n\nUse Power > Exit to Desktop, sign in from the XMB desktop window, then return to kiosk mode."),
                    MessageKind::Page);
                emit changed();
                return;
            }
            showFriendsErrors_=true;discordFriends_.signIn();
        }
        return;
    }
    showFriendsErrors_=showErrors;friendsRefreshing_=true;discordFriendsError_=QStringLiteral("Refreshing Discord friends")+QChar(0x2026);rebuildFriends();emit changed();
    discordFriends_.refresh();
}
void Shell::rebuildFriends() {
    for(int c=0;c<categories_.size();++c)if(categories_[c].id=="friends") {
        auto& entries=categories_[c].entries;
        const QString selected=entries.isEmpty()?QString{}:entries[std::clamp(selections_[c],0,int(entries.size())-1)].id;
        const bool hadFriends=std::any_of(entries.cbegin(),entries.cend(),[](const Entry& e){return e.id.startsWith("discord-friend:");});
        entries=staticFriendEntries_;
        for(const auto& person:discordFriendList_) {
            auto e=item("discord-friend:"+person.id,person.name,"tex_Avatar_Default","explore_category_friend",Action::OpenUrl,"https://discord.com/channels/@me/"+person.id);
            e.friendRow=true;e.presenceKnown=person.presence>=0;e.presenceState=person.presence>0?1:0;e.statusText=person.status;
            e.profileUrl=QStringLiteral("https://discord.com/users/")+person.id;e.artworkUrl=person.avatarUrl;e.artwork=discordFriends_.avatar(person.avatarUrl);entries.push_back(std::move(e));
        }
        // Signed out, the row starts the OAuth sign-in (or says how to set it up); signed in, it opens Discord.
        auto open=discordFriends_.signedIn()
            ?item("discord-friends:open","Open Discord Friends","item_tex_NewFriend","explore_category_friend",Action::OpenUrl,"https://discord.com/channels/@me")
            :item("discord-friends:open","Sign In to Discord","item_tex_NewFriend","explore_category_friend",Action::RefreshFriends);
        // The row's second line keeps to the first sentence (a long one overlaps the next row); the full message
        // is on the page a sign-in or refresh puts up, and Discord Connection has the setup steps.
        QString detail=discordFriendsError_.isEmpty() && discordFriendList_.isEmpty()?QStringLiteral("Your Discord friends list is empty."):discordFriendsError_;
        if(const int stop=detail.indexOf(QLatin1String(". "));stop>0)detail.truncate(stop+1);
        open.detail=detail;entries.push_back(std::move(open));
        entries.push_back(item("discord-friends:refresh","Refresh Discord Friends","item_tex_Players","explore_category_friend",Action::RefreshFriends));
        const QString setup=discord::setupText(discordFriends_.redirectUri());
        auto connection=item("discord-friends:setup","Discord Connection","item_tex_ChatRoom","explore_category_friend",Action::Information,setup);connection.detail=QStringLiteral("How to set up Discord Friends.");entries.push_back(std::move(connection));
        selections_[c]=0;
        if(hadFriends || discordFriendList_.isEmpty())for(int i=0;i<entries.size();++i)if(entries[i].id==selected){selections_[c]=i;break;}
    }
}
Shell::Shell(QString dataDirectory,Assets& assets,QObject* parent):QObject(parent),
    assets_(assets),preferences_(dataDirectory),library_(),interactionAudio_(assets.root()),profiles_(dataDirectory),
    dataDirectory_(dataDirectory),
    steamArtwork_(std::make_unique<SteamArtwork>(QDir(dataDirectory).filePath("cache/steam"))),
    rawgArtwork_(std::make_unique<RawgArtwork>(QDir(dataDirectory).filePath("cache"))),
     importedArt_(std::make_unique<ImportedArt>(QDir(dataDirectory).filePath("cache"))),
     player_(std::make_unique<QMediaPlayer>()),audio_(std::make_unique<QAudioOutput>()),video_(std::make_unique<QVideoSink>()) {
    xmb::bootprof::mark("Shell members");
    QDir().mkpath(dataDirectory);
    // The resume-point format change (audit/MEDIA-CONTROLS.md): a data directory written by the earlier
    // build holds {id: milliseconds} with no path, so those entries are resolved or dropped here, once,
    // before anything can list or resume them.
    migrateResumePoints();
    // P3 start: Automatic Login signs its user in directly; without it (and with two or more users) the XMB
    // starts logged out on the console's login column. A file without the autoLogin key starts as the last
    // selected user, as every earlier build did (Profiles::autoLoginId).
    if(profiles_.startsSignedIn()) {
        const QString start=profiles_.startupUser();
        if(!start.isEmpty() && start!=profiles_.activeId()) {
            const QString previous=profiles_.activeId();
            if(profiles_.select(start) && !preferences_.setProfile(start))profiles_.select(previous);
        }
        qInfo().noquote()<<"profiles: start signed in as"<<profiles_.activeId()
            <<(profiles_.autoLoginId()==profiles_.activeId()?"(automatic login, or the last user of a file without the autoLogin key)":"(only user)");
    } else {
        loggedOut_=true;
        category_=0;
        qInfo().noquote()<<"profiles: start logged out (no automatic login user); last user"<<profiles_.activeId();
    }
    xmb::bootprof::mark("Shell migrate+profiles");
    playlists_.open(dataDirectory_,profiles_.activeId());
    xmb::bootprof::mark("Shell playlists");
    const QString sys="explore_category_sysconf",full="explore_plugin_full";
    const auto friendText=[&assets](const QString& id,const QString& fallback){return assets.text("explore_category_friend",id,fallback);};
    categories_={
        {"user",assets_.text("explore_plugin_full","msg_user","Users"),full,"user_tex_load",{item("new-user",assets_.text("explore_plugin_full","msg_new_user_create","Create New User"),"item_tex_NewUser"),item("user","User","user_tex_login")}},
        {"settings",assets_.text("explore_plugin_full","msg_setting","Settings"),"qgl/icontex","2n",{
            item("update",assets_.text("explore_category_sysconf","msg_update","System Update"),"tex_update",sys,Action::SettingsPage,"update"),item("game",assets_.text("explore_category_sysconf","msg_game_setting","Game Settings"),"tex_game",sys,Action::SettingsPage,"game"),
            item("video",assets_.text("explore_category_sysconf","msg_video_setting","Video Settings"),"tex_bddvd",sys,Action::SettingsPage,"video"),item("music",assets_.text("explore_category_sysconf","msg_music_setting","Music Settings"),"tex_music",sys,Action::SettingsPage,"music"),
            item("chat",assets_.text("explore_category_sysconf","msg_chat_setting","Chat Settings"),"tex_chat",sys,Action::SettingsPage,"chat"),item("system",assets_.text("explore_category_sysconf","msg_console_setting","System Settings"),"tex_console",sys,Action::SettingsPage,"system"),
            item("theme",assets_.text("explore_category_sysconf","msg_theme_settings","Theme Settings"),"tex_thema",sys,Action::SettingsPage,"theme"),item("date",assets_.text("explore_category_sysconf","msg_datetime_setting","Date and Time Settings"),"tex_datetime",sys,Action::SettingsPage,"date"),
            item("power",assets_.text("explore_category_sysconf","msg_power_saving_setting","Power Save Settings"),"tex_power",sys,Action::SettingsPage,"power"),item("device",assets_.text("explore_category_sysconf","msg_pd_setting","Accessory Settings"),"tex_pd",sys,Action::SettingsPage,"device"),
            item("print",assets_.text("explore_category_sysconf","msg_printer_settings","Printer Settings"),"tex_printer",sys,Action::SettingsPage,"print"),item("display",assets_.text("explore_category_sysconf","msg_display_setting","Display Settings"),"tex_display",sys,Action::SettingsPage,"display"),
            item("sound",assets_.text("explore_category_sysconf","msg_sound_setting","Sound Settings"),"tex_sound",sys,Action::SettingsPage,"sound"),item("security",assets_.text("explore_category_sysconf","msg_security_setting","Security Settings"),"tex_security",sys,Action::SettingsPage,"security"),
            item("remote",assets_.text("explore_category_sysconf","msg_remoteplay_setting","Remote Play Settings"),"tex_remote",sys,Action::SettingsPage,"remote"),item("network",assets_.text("explore_category_sysconf","msg_net_setting","Network Settings"),"tex_network",sys,Action::SettingsPage,"network")}},
        // ---- The three media columns ------------------------------------------------------------------
        // The console's own row sets, in its own order, then this build's host-folder rows LAST and marked
        // native (Entry::source = "native"). FIDELITY-MEDIA V1/M1/P1 measured 0 of the console's 8 media-column
        // rows in this build: Video is BD Data Utility / Search for Media Servers / Video Editor & Uploader,
        // Music is Search for Media Servers / Playlists and Photo is Search for Media Servers / Photo Gallery /
        // Playlists, from category_video|music|photo.xml's root views. resolveMediaColumns() re-reads those
        // definitions on every start and rewrites these rows from them (titles through the column's own RCO,
        // icons from the definition's icon_rsc where it carries one); this table is both the fallback for a
        // flash image without them and the declaration of the native rows. Order is the whole point, so the
        // console's rows come first even in the fallback.
        {"photo",assets_.text("explore_plugin_full","msg_photo","Photo"),"qgl/icontex","3n",{
            item("dlna-scan",assets_.text("explore_plugin_full","msg_scan_mediaserver","Search for Media Servers"),"item_tex_dlna_scan","explore_category_photo",Action::DlnaScan),
            item("gallery",assets_.text("explore_plugin_full","msg_photo_gallery","Photo Gallery"),"","file",Action::PhotoGallery),
            item("playlists",assets_.text("explore_plugin_full","msg_playlists","Playlists"),"tex_playlist","explore_category_photo"),
            // Native rows (FIDELITY-MEDIA P1's "10 native-only rows"): the library folder, the one settings page
            // that has no other surface (the folder picker is the first row inside the library page). They stay because each is a feature's only door.
            item("library","Photo Library","item_tex_plain_folder",full,Action::Library),
            item("options",assets_.text("explore_category_sysconf","msg_photo_setting","Photo Settings"),"tex_photo",full,Action::SettingsPage,"photo")}},
        {"music","Music","qgl/icontex","4n",{
            item("dlna-scan",assets_.text("explore_plugin_full","msg_scan_mediaserver","Search for Media Servers"),"item_tex_dlna_scan","explore_category_music",Action::DlnaScan),
            item("playlists",assets_.text("explore_plugin_full","msg_playlists","Playlists"),"tex_playlist","explore_category_music"),
            // Native rows: the library (its Choose Media Folder row lives inside it). Music Settings is dropped from this column because the
            // Settings column's own "Music Settings" row opens the same page (id "music", Action::SettingsPage).
            item("library","Music Library","item_tex_plain_folder",full,Action::Library),
            // Spotify (spotify_shell.cpp): browse the account's library and play on a Spotify Connect device.
            item("spotify","Spotify","item_tex_plain_folder",full,Action::SpotifyApp)}},
        {"video","Video","qgl/icontex","5n",{
            item("bddata",assets_.text("explore_plugin_full","msg_bd_data_utility","BD Data Utility"),"item_tex_plain_folder","explore_category_video"),
            item("dlna-scan",assets_.text("explore_plugin_full","msg_scan_mediaserver","Search for Media Servers"),"item_tex_dlna_scan","explore_category_video",Action::DlnaScan),
            item("video-editor",assets_.text("explore_plugin_full","msg_video_editor_and_upload","Video Editor & Uploader"),"item_tex_upload","explore_category_video"),
            // Native rows. Continue Watching is the surface a couch user wants first and the one row that works
            // before any library folder has been chosen; Action::Library is the existing "open a collection of
            // this column's own content" action and Shell::activate() recognises this row by id and builds the
            // page from the remembered resume points instead of reading a folder (audit/MEDIA-CONTROLS.md).
            // Video Settings is dropped here for the same reason as Music Settings above.
            item("continue","Continue Watching","item_tex_plain_folder",full,Action::Library),
            item("library","Video Library","item_tex_plain_folder",full,Action::Library)}},
        {"tv",assets_.text("explore_plugin_full","msg_tv_video_service","TV/Video Services"),"qgl/icontex","35n", /* normal-mapped like the others; tex_video is 46 px */{item("services","My Channels","tex_video")}},
        {"game",assets_.text("explore_plugin_full","msg_game","Game"),"qgl/icontex","6n",{
            // Row art is the firmware's own `icon_rsc` per segment view of category_game.xml, read this pass.
            // The PS Vita and minis/PSP utility rows are dropped (this build runs no handheld content), so
            // the column keeps Game Data, Memory Card and the PS2/PS3 Saved Data utilities plus the Store and
            // Artwork Settings. The remaining folders keep the firmware's own textures (audit FIDELITY-SURFACES 3.1b).
            item("data",assets_.text("explore_plugin_full","msg_gamedata_utility","Game Data Utility"),"tex_album_icon","explore_plugin_full"),
            item("memory",saveDataTitle(assets_,"memory"),"item_tex_ps12util","explore_plugin_full",Action::SaveData,"memory"),
            item("ps2",saveDataTitle(assets_,"ps2"),"item_tex_ps3util","explore_plugin_full",Action::SaveData,"ps2"),
            item("ps3",saveDataTitle(assets_,"ps3"),"item_tex_ps3util","explore_plugin_full",Action::SaveData,"ps3"),
            item("store","PlayStation Store","item_tex_ps_store","explore_plugin_full"),
            item("artwork-settings",QObject::tr("Artwork Settings"),"item_tex_plain_folder","explore_plugin_full",Action::ArtworkSettings)}},
        {"network",assets_.text("explore_plugin_full","msg_net","Network"),"qgl/icontex","7n",{
            item("manual",assets_.text("explore_plugin_full","msg_onlinemanual","Online Instruction Manuals"),"tex_onlinemanual","explore_category_network"),
            item("remote",assets_.text("explore_plugin_full","msg_psp_connection","Remote Play"),"tex_premo","explore_category_network"),
            item("browser",assets_.text("explore_plugin_full","msg_browser","Internet Browser"),"tex_browser","explore_category_network"),
            item("search",assets_.text("explore_plugin_full","msg_internet_search","Internet Search"),"tex_kensaku","explore_category_network"),
            item("downloads",assets_.text("explore_plugin_full","msg_download_control","Download Management"),"tex_dl_manage","explore_category_network",Action::SteamDownloads)}},
        {"psn","PlayStation Network","xmb_plugin_normal","tex_psn", /* 128x128; explore_plugin_full holds a 46x46 copy */{
            // Sign In opens the older firmware's sign-in page and always ends in the truthful "not connected" page; Account
            // Management pushes the older firmware's sub-list, every leaf of which says what connection it would need
            // (psn_shell.cpp). The old column listed one or the other depending on the sign-in state; this build is never
            // signed in, so both rows stay.
            // The signed-out row carries the firmware's own content-info backdrop: explore_category_psn.prx pairs
            // msg_signup with /dev_flash/vsh/resource/explore/icon/cinfo-bg-signup.jpg (1920x1080; the bgsd copy is
            // the 640x480 SD one), and the console column focused on Sign Up draws it full screen in place of the
            // wave (parity column-psn). It rides the PIC1 slot, so it keeps the PIC1 dwell and fades.
            [&]{auto row=item("signin",assets_.text("explore_plugin_full","msg_signin","Sign In"),"tex_Sign_In","explore_plugin_full",Action::PsnSignIn);
                const QString backdrop=QDir(assets_.root()).filePath(QStringLiteral("vsh/resource/explore/icon/cinfo-bg-signup.jpg"));
                if(QFileInfo(backdrop).isFile())row.backgroundPath=backdrop;return row;}(),
            [&]{auto row=item("account",assets.text("explore_category_psn","msg_account_manage","Account Management"),"item_tex_account","explore_category_psn",Action::PsnPage,"root");
                row.detail=assets.text("explore_category_psn","msg_can_change_psn_account_psstore_setteing","Adjust settings for your account or for purchases made at PlayStation(R)Store.");return row;}(),
            item("trophy",assets_.text("explore_plugin_full","msg_trophy_collection","Trophy Collection"),"item_tex_trophy"),item("store","PlayStation Store","item_tex_ps_store","explore_plugin_full")}},
        {"friends",assets_.text("explore_plugin_full","msg_friend","Friends"),"qgl/icontex","8n",{
            // category_friend.xml: items, icons and titles are the firmware's (explore_category_friend); PSN-backed
            // features answer with the firmware's own empty-state messages.
            // Row order and fixed rows are the older firmware's (recording m2, 45 s): Block List, Add a Friend, Players Met,
            // Start New Chat, Message Box, then the friends. m2 shows no Chat Room (Text Only) row, so it is not listed.
            item("block",friendText("msg_ignore_list","Block List"),"item_tex_IgnoreList","explore_category_friend",Action::Information,friendText("msg_error_not_registered","No persons have been added.")),
            item("add",friendText("msg_friend_register","Add a Friend"),"item_tex_NewFriend","explore_category_friend"),
            item("players",friendText("msg_play_with","Players Met"),"item_tex_Players","explore_category_friend",Action::Information,friendText("msg_error_no_player","No players were found.")),
            item("chat",friendText("msg_start_new_chat2","Start New Chat"),"item_tex_NewAvc","explore_category_friend"),
            item("messages",friendText("msg_msg_box","Message Box"),"item_tex_Messages","explore_category_friend",Action::SettingsPage,"messages"),}}
    };
    // The Network column's rows come from the firmware's own category_network.xml (the proof of the
    // XMBML-driven column mechanism); it keeps the list above when the definition cannot be read.
    xmb::bootprof::mark("Shell categories literal");
    resolveNetworkColumn();
    xmb::bootprof::mark("Shell resolveNetworkColumn");
    // The three media columns are the same mechanism (category_video|music|photo.xml): the console's own rows
    // in its own order, then this build's native rows marked as such. See resolveMediaColumns().
    resolveMediaColumns();
    xmb::bootprof::mark("Shell resolveMediaColumns");
    // The Game column's row art, as one line per row: the texture each row binds and the container it is read
    // from. Five of the seven rows changed binding this pass (category_game.xml's icon_rsc), so the log is the
    // record a scripted run greps instead of reading pixels (FIDELITY-SURFACES 3.1b).
    for(const auto& category:categories_)if(category.id==QStringLiteral("game")) {
        QStringList bound;
        for(const auto& entry:category.entries)bound<<entry.id+QStringLiteral("=")+entry.container+QLatin1Char(':')+entry.texture;
        qInfo().noquote()<<"xmbml: game column row art ("<<bound.size()<<" rows)"<<bound.join(QStringLiteral(" "));
    }
    // The Settings column is the firmware's own definition (Phase 11.1, audit/SETTINGS-FIRMWARE.md
    // 1.1-1.2): category_sysconf.xml's root view names #seg_fixed_items, whose 18 tables give the
    // column's rows in document order. The 16 rows a retail console shows keep that order, with the
    // RCO's own title, info line and tex_* icon; edy and console_qa are omitted with a logged reason,
    // and the three child=segment rows lose their second label line (fo_lbl2_alpha=0). The resolver
    // keeps each id's native action, value and setting, so every page and theme icon still applies.
    if(const auto rows=settingsColumnEntries(categories_[1].entries,assets_);!rows.isEmpty())
        categories_[1].entries=rows;
    else qWarning().noquote()<<"xmbml: settings column keeps its built-in rows";
    // The resolved tex_* name is in Entry::texture and in the entry dump, but this renderer draws the
    // named RCO icon through drawItemGlyph's white item-glyph material, while the frame's brass settings
    // icon is the qgl icon program addressed by numeric id. Until the icon program takes a named RCO
    // texture (Phase 11.4/13), these ids keep the frame's material instead of a white outline.
    // QGL normal maps carry the original embossed silhouettes. IDs were checked
    // against a contact sheet and the user's reference recording; unknown shapes
    // keep their named RCO artwork rather than guessing a numeric ID.
    const QMap<QString,int> normalMaps{{"update",9},{"game",14},{"video",10},{"music",12},
        {"system",13},{"theme",24},{"date",15},{"power",57},{"device",16},{"display",17},
        {"sound",18},{"security",19},{"remote",21},{"network",20},{"chat",43},{"print",11}};
    for(auto& entry:categories_[1].entries)if(normalMaps.contains(entry.id)) {
        entry.container="qgl/icontex";entry.texture=QString::number(normalMaps[entry.id])+"n";
    }
    // The icons a PS3 theme can replace, by its icontable ids (the firmware's own theme, dev_flash
    // vsh/resource/theme/01.p3t, carries all of these). Media libraries and folders keep the system's pictures.
    static const QHash<QString,QString> themeCategoryIcons{{"user","icon_user"},{"settings","icon_setting"},{"photo","icon_photo"},
        {"music","icon_music"},{"video","icon_video"},{"tv","icon_tv"},{"game","icon_game"},{"network","icon_network"},{"friends","icon_friend"}};
    static const QHash<QString,QString> themeEntryIcons{
        {"settings/update","icon_update"},{"settings/game","icon_game_setting"},{"settings/video","icon_bdvd_setting"},
        {"settings/music","icon_music_setting"},{"settings/chat","icon_chat_setting"},{"settings/system","icon_system_setting"},
        {"settings/theme","icon_theme_setting"},{"settings/date","icon_datetime_setting"},{"settings/power","icon_powersave_setting"},
        {"settings/device","icon_accessory"},{"settings/print","icon_printer_setting"},{"settings/display","icon_display_setting"},
        {"settings/sound","icon_sound_setting"},{"settings/security","icon_security_setting"},{"settings/remote","icon_remoteplay_setting"},
        {"settings/network","icon_network_setting"},{"music/options","icon_music_setting"},{"video/options","icon_bdvd_setting"},
        {"game/data","icon_gamedata"},{"game/memory","icon_vmc"},{"game/ps3","icon_savedata"},{"game/psp","icon_savedata_minis"},
        {"network/manual","icon_onlinemanual"},{"network/premo","icon_remoteplay"},{"network/browser","icon_browser"},
        {"network/kensaku","icon_inet_search"},{"network/dlctrl","icon_download"},{"psn/trophy","icon_trophy"},
        {"friends/add","icon_addfriend"},{"friends/players","icon_playermet"},{"friends/chatroom","icon_chatroom_text"},
        {"friends/chat","icon_chat"},{"friends/messages","icon_mbox"},{"friends/block","icon_blocklist"}};
    for(auto& category:categories_) {
        category.themeIcon=themeCategoryIcons.value(category.id);
        for(auto& entry:category.entries)entry.themeIcon=themeEntryIcons.value(category.id+"/"+entry.id);
    }
    xmb::bootprof::mark("Shell settings column");
    previewPlayer_=std::make_unique<QMediaPlayer>();
    previewAudio_=std::make_unique<QAudioOutput>();
    previewPlayer_->setAudioOutput(previewAudio_.get());
    previewDebounce_.setSingleShot(true);
    previewDebounce_.setInterval(350);
    connect(&previewDebounce_,&QTimer::timeout,this,[this]{
        if(activePreviewPath_.isEmpty() || !previewPlayer_)return;
        previewPlayer_->setSource(QUrl::fromLocalFile(activePreviewPath_));
        previewPlayer_->play();
    });
    connect(previewPlayer_.get(),&QMediaPlayer::errorOccurred,this,[this](QMediaPlayer::Error,const QString&){
        stopPreviewAudio();
    });
    connect(this,&Shell::changed,this,&Shell::syncPreviewAudio);
    selections_.fill(0,categories_.size());
    // The tenth column (FIDELITY-ROOT-BAR C1/#5): built like every other category above, then dropped here when
    // `appearance/tvColumn` is off, so the bar, the navigation clamps and the entry dump all follow categories_.
    // In-game XMB rows survive any column rebuild (refreshContent and friends replace category entries).
    connect(this,&Shell::changed,this,[this]{if(inGame_)syncInGameRows();});
    syncTvColumn();
    rebuildUsers();
    xmb::bootprof::mark("Shell rebuildUsers");
    addInstalledApps();
    xmb::bootprof::mark("Shell addInstalledApps");
    initSteamTrophies();
    probeHddContent();
    for(const auto& category:categories_)if(category.id=="friends")staticFriendEntries_=category.entries;
    discordFriends_.configure(dataDirectory_);
    xmb::bootprof::mark("Shell discord configure");
    if(!diagnostics::safeMode())discordFriends_.restoreSession();
    xmb::bootprof::mark("Shell discord restoreSession");
    connect(&discordFriends_,&DiscordClient::loaded,this,[this](const QVector<DiscordFriend>& friends,const QString& error){
        if(error.isEmpty())discordFriendList_=friends;discordFriendsError_=error;friendsRefreshing_=false;rebuildFriends();emit changed();
        if(error.isEmpty())friendsAge_.restart();
        if(showFriendsErrors_ && !error.isEmpty()){showMessage("Discord Friends",error,MessageKind::Page);emit changed();}
        showFriendsErrors_=false;
        if(error.isEmpty() && !diagnostics::safeMode())for(const auto& person:friends)if(!person.avatarUrl.isEmpty())discordFriends_.fetchAvatar(person.avatarUrl);
    });
    connect(&discordFriends_,&DiscordClient::avatarReady,this,[this](const QString& url,const QImage& image){
        for(auto& category:categories_)if(category.id=="friends")for(auto& entry:category.entries)if(entry.artworkUrl==url)entry.artwork=image;
        emit changed();
    });
    connect(&steamOwned_,&SteamOwned::loaded,this,[this](const OwnedGameList& games,const QString& error,bool needsKey){
        ownedInFlight_=false;
        // The response belongs to the account the request named. If Steam's account changed since (the content
        // rescan moved steamId_), it must not become the new account's list: drop it and ask for the current one.
        if(ownedResponseIsStale(steamOwned_.requestedId(),steamId_)) {
            qInfo().noquote()<<"steam owned: dropped a response for a previous account; asking for the current one";
            refreshOwnedGames();
            return;
        }
        noteApiKeyOwnedResult(games.size(),error);   // reports a just-saved key's outcome on the API Keys page
        if(!error.isEmpty()){if(needsKey)qInfo()<<"steam owned: no API key configured";else qWarning().noquote()<<"steam owned:"<<error;return;}
        QString signature;
        for(const auto& game:games)signature+=game.appId+(game.installed?QStringLiteral("+") :QStringLiteral("-"));
        QString collectionsError;
        const auto collections=scanSteamCollections(steamId_,&collectionsError);
        for(const auto& collection:collections)signature+=collection.id;
        if(signature==ownedSignature_)return; // nothing changed: keep the current column
        ownedSignature_=signature;
        ownedGames_=games;
        ownedFromKeyless_=false;   // Valve's list replaces the account's local stand-in
        baseCollections_=collections;
        steamOverlay_=loadSteamUserOverlay(dataDirectory_);
        collections_=mergeSteamCollectionsWithOverlay(baseCollections_,steamOverlay_);
        qInfo()<<"steam owned:"<<games.size()<<"games in"<<collections_.size()<<"collections";
        refreshContent();
    });
    connect(steamArtwork_.get(),&SteamArtwork::loaded,this,[this](const QString& id,const QImage& image){
        bool touched=false;
        const auto apply=[&](Entry& e){if((e.id=="steam:"+id || e.id=="store:"+id) && !e.logoArt && !rawgArtworkPaths_.contains(e.id)){
            const auto override=steamArtworkOverride(dataDirectory_,id);
            if(!override.row.isEmpty())return;
            // Inside a page the row is an ordinary item: the same centre square as steamFolderEntries() decodes, so
            // rows that fill in later match the first ones instead of turning into wide tiles over their titles.
            if(!e.gameTile && !image.isNull() && image.width()!=image.height()) {
                const int side=std::min(image.width(),image.height());
                e.artwork=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side);
            } else e.artwork=image;
            touched=true;
        }};
        for(auto& category:categories_)for(auto& e:category.entries)apply(e);
        // A Steam library folder may be the open page: fill its rows too, so a folder opens with
        // placeholders and the cached headers arrive without a second visit.
        for(auto& page:pages_)for(auto& e:page.entries)apply(e);
        if(!touched)return;
        emit changed();
    });
    // PS3 look: a logo that just arrived from the CDN replaces the row's header art (an override still wins).
    connect(steamArtwork_.get(),&SteamArtwork::logoReady,this,[this](const QString& id,const QString& path){
        if(!steamArtworkOverride(dataDirectory_,id).row.isEmpty())return;
        const QImage logo=logoTiles::loadLogo(path);
        if(logo.isNull())return;
        bool touched=false;
        const auto apply=[&](Entry& e){
            if(e.id!="steam:"+id || e.action==Action::SteamFolder)return;
            if(e.gameTile){e.artwork=logo;e.rawgArtworkVisible=false;}else e.artwork=logoTiles::onSquare(logo);
            e.logoArt=true;touched=true;
        };
        for(auto& category:categories_)for(auto& e:category.entries)apply(e);
        for(auto& page:pages_)for(auto& e:page.entries)apply(e);
        if(touched)emit changed();
    });
    connect(importedArt_.get(),&ImportedArt::logoReady,this,[this](const QString& id,const QString& path){
        if(!id.startsWith(QStringLiteral("custom:")))return;
        const QString appId=id.mid(7);
        bool eligible=false;
        for(const auto& app:contentApps_)if(app.id==appId)eligible=app.kind==QStringLiteral("game") && fetchableApps_.contains(appId);
        if(!eligible)return;
        const QImage logo=logoTiles::loadLogo(path);
        if(logo.isNull())return;
        bool touched=false;
        const auto apply=[&](Entry& e){
            if(e.id!=id)return;
            if(e.gameTile){e.artwork=logo;e.rawgArtworkVisible=false;}else e.artwork=logoTiles::onSquare(logo);
            e.logoArt=true;touched=true;
        };
        for(auto& category:categories_)for(auto& e:category.entries)apply(e);
        for(auto& page:pages_)for(auto& e:page.entries)apply(e);
        if(touched)emit changed();
    });
    connect(steamArtwork_.get(),&SteamArtwork::heroReady,this,[this](const QString&,const QString&){emit changed();});
    connect(rawgArtwork_.get(),&RawgArtwork::ready,this,[this](const QString& id,const QString& title,const QString& path,const QImage& preview){
        bool touched=false;
        const auto eligible=[&](const Entry& entry) {
            if(entry.id!=id || entry.title!=title || !entry.gameTile || entry.logoArt)return false;
            if(id.startsWith(QStringLiteral("steam:"))) {
                const auto override=steamArtworkOverride(dataDirectory_,id.mid(6));
                return override.row.isEmpty();
            }
            if(id.startsWith(QStringLiteral("custom:"))) {
                const QString appId=id.mid(7);
                for(const auto& app:contentApps_)if(app.id==appId)return app.kind==QStringLiteral("game") && fetchableApps_.contains(appId);
            }
            return false;
        };
        const auto apply=[&](Entry& entry) {
            if(!eligible(entry))return;
            entry.artwork=preview;
            entry.rawgArtworkVisible=true;
            rawgArtworkPaths_.insert(id,path);
            touched=true;
        };
        for(auto& category:categories_)for(auto& entry:category.entries)apply(entry);
        for(auto& page:pages_)for(auto& entry:page.entries)apply(entry);
        if(touched)emit changed();
    });
    connect(rawgArtwork_.get(),&RawgArtwork::status,this,[this](const QString& status){
        artworkStatus_=status;
    });
    // Imported games: the key-free Steam store match (imported_art.h). RAWG art, when present, already won.
    connect(importedArt_.get(),&ImportedArt::ready,this,[this](const QString& id,const QString& title,const QString& header,const QString& hero,const QImage& preview){
        if(!id.startsWith(QStringLiteral("custom:")) || rawgArtworkPaths_.contains(id))return;
        const QString appId=id.mid(7);
        bool eligible=false;
        for(const auto& app:contentApps_)if(app.id==appId)eligible=app.kind==QStringLiteral("game") && app.title==title && fetchableApps_.contains(appId);
        if(!eligible)return;
        importedArtPaths_.insert(id,header);
        if(!hero.isEmpty())importedHeroPaths_.insert(id,hero);
        bool touched=false;
        const auto apply=[&](Entry& entry){
            if(entry.id!=id || entry.title!=title || !entry.gameTile || entry.logoArt)return;
            entry.artwork=preview;touched=true;
        };
        for(auto& category:categories_)for(auto& entry:category.entries)apply(entry);
        for(auto& page:pages_)for(auto& entry:page.entries)apply(entry);
        if(touched)emit changed();
    });
    connect(importedArt_.get(),&ImportedArt::heroReady,this,[this](const QString& id,const QString& hero){
        importedHeroPaths_.insert(id,hero);
        emit changed();
    });
    connect(importedArt_.get(),&ImportedArt::status,this,[this](const QString& status){
        artworkStatus_=status;
    });
    // Steam Store: the browse page is an ordinary XMB page, and every row hands off to Steam for
    // the actual purchase/install. No store page is fabricated while a request is in flight.
    connect(&steamStore_,&SteamStore::loaded,this,[this](const StoreItemList& items,const QString& query,const QString& error){
        if(!error.isEmpty()){showMessage(QObject::tr("Steam Store"),error,MessageKind::Page);emit changed();return;}
        Page page;page.title=query.isEmpty()?QObject::tr("Steam Store"):query;
        const QString cache=QDir(dataDirectory_).filePath(QStringLiteral("cache/steam"));
        QStringList missingArt;
        int decoded=0;
        for(const auto& row:items) {
            storeItemsById_.insert(row.appId,row);
            auto e=item("store:"+row.appId,row.title,"game_tex_default_ps3","explore_plugin_full",
                Action::InstallSteam,row.appId);
            const QString price=SteamStore::priceText(row);
            e.detail=price.isEmpty()?QObject::tr("Open in Steam"):price;
            if(decoded<64) {
                QImageReader reader(SteamArtwork::cachePath(cache,row.appId));
                if(reader.canRead()) {
                    const auto size=reader.size();
                    if(size.isValid() && size.width()<=16384 && size.height()<=16384) {
                        reader.setScaledSize(size.scaled(512,288,Qt::KeepAspectRatio));
                        const auto image=reader.read();
                        if(!image.isNull()) {
                            const int side=std::min(image.width(),image.height());
                            e.artwork=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side);
                            ++decoded;
                        }
                    }
                }
            }
            if(e.artwork.isNull())missingArt.push_back(row.appId);
            page.entries.push_back(std::move(e));
        }
        if(page.entries.isEmpty()){
            showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
            emit changed();return;
        }
        if(!missingArt.isEmpty() && qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())
            steamArtwork_->refresh(missingArt);
        // Verification hook: the store page is dumped next to the catalogue for scripted checks.
        if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
            QJsonArray rows;
            for(const auto& e:page.entries)rows.push_back(QJsonObject{{"id",e.id},{"title",e.title},
                {"detail",e.detail},{"action",int(e.action)}});
            QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".store.json");
            if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(QJsonObject{{"title",page.title},
                {"rows",rows},{"count",rows.size()}}).toJson());
        }
        pages_.push_back(std::move(page));
        emit changed();
    });
    connect(&steamStore_,&SteamStore::busyChanged,this,[this](bool busy){
        status_=busy?QObject::tr("Asking the Steam store..."):QString();
        emit changed();
    });
    connect(&steamRefresh_,&QTimer::timeout,this,[this]{
        if(categories_[category_].id=="friends" && discordFriends_.signedIn() && !diagnostics::safeMode())refreshDiscordFriends();
    });
    steamRefresh_.start(60000);
    // The Download Management page is a snapshot of Steam's manifests. A pad has no F5, so left alone the
    // percentages would sit still while Steam works. Every 5 s the page re-reads the queue, but only when
    // nothing is drawn over it (an information page, the options panel, a wait page) and no media is open.
    connect(&downloadsRefresh_,&QTimer::timeout,this,[this]{
        if(!diagnostics::safeMode() && !mediaOpen_ && !inGame_ && !busy() &&
           qEnvironmentVariable("XMB_STEAM_ACTIVITY")!=QLatin1String("0") && !qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES"))
            pollSteamDownloadsBackground();
        if(pages_.isEmpty() || !pages_.last().downloads || !message_.isEmpty() || optionsOpen_ || mediaOpen_ || busy())return;
        if(pages_.last().seerrDownloads)refreshSeerrDownloads();
        reloadSteamDownloads();
    });
    downloadsRefresh_.start(5000);
    steamWatch_.setInterval(1000);
    adoptedWatch_.setInterval(250);
    connect(&adoptedWatch_,&QTimer::timeout,this,&Shell::pollAdopted);
    connect(&steamWatch_,&QTimer::timeout,this,&Shell::pollSteamGame);
    steamSweepClock_.start();
    steamSweep_.setInterval(400);
    connect(&steamSweep_,&QTimer::timeout,this,&Shell::sweepSteamWindows);
    connect(&steamStarter_,&steamhide::ClientStarter::status,this,[this](const QString& text){steamStartShow(text);});
    connect(&steamStarter_,&steamhide::ClientStarter::needsSignIn,this,[this](const QString& text){
        steamStartShow(text);
        armSteamSweep(10*60*1000);   // the sweep brings Steam's sign-in window forward; it never hides it
    });
    connect(&steamStarter_,&steamhide::ClientStarter::ready,this,[this]{
        steamStartClear();
        armSteamSweep(10000);
        auto waiter=std::move(steamStartWaiter_);steamStartWaiter_=nullptr;
        if(waiter)waiter();
        emit changed();
    });
    connect(&steamStarter_,&steamhide::ClientStarter::failed,this,[this](const QString& text){
        const QString title=steamStartTitle_;
        steamStartClear();
        steamStartWaiter_=nullptr;steamLaunchPending_=false;
        if(title.isEmpty())notify(QObject::tr("Steam"),text);
        else showMessage(title,text,MessageKind::Page);
        emit changed();
    });
    connect(&steamQuitter_,&steamquit::Quitter::finished,this,[this](int stage,const QString& survivors){
        const QString appId=steamGameId_;
        if(stage>0) {
            quitStage_=stage;
            static const char* const stages[]={"none","cooperative (WM_CLOSE)","terminate","kill"};
            qInfo().noquote()<<"ingame: quit: every game process is gone after stage"<<stages[std::clamp(stage,0,3)]<<"title="+quitTitle_;
            QTimer::singleShot(8000,this,[this,appId]{
                if(steamGameId_!=appId || appId.isEmpty())return;
                qWarning().noquote()<<"ingame: quit: Steam still reports"<<appId<<"running 8 s after the game processes ended; the registry watcher decides when the XMB returns";
            });
            return;
        }
        qWarning().noquote()<<"ingame: quit stage 3 failed: still running:"<<survivors;
        quitStage_=0;
        showMessage(quitTitle_,QObject::tr("The game could not be closed. These processes are still running: %1. They may be protected or run with higher rights.").arg(survivors),MessageKind::Page);
        emit changed();
    });
    discordFriendsError_=discordFriends_.configured()?QStringLiteral("Select Refresh Discord Friends to sign in."):(discordFriends_.unset()?QStringLiteral("Not set up yet. Discord Connection says how."):discordFriends_.configurationError());
    // Test only: XMB_TEST_FRIENDS=<json file> lists fixture friends ([{"id","name","presence":"online|offline","status"}]) so the
    // Friends column can be captured without Discord. Nothing is sent anywhere; unset in every real run.
    QHash<QString,QImage> fixtureAvatars;
    if(const QString fixture=qEnvironmentVariable("XMB_TEST_FRIENDS");!fixture.isEmpty()) {
        QFile file(fixture);
        if(file.open(QIODevice::ReadOnly))for(const auto& value:QJsonDocument::fromJson(file.readAll()).array()) {
            const auto o=value.toObject();DiscordFriend person;person.id=o.value("id").toString();person.name=o.value("name").toString();
            const QString presence=o.value("presence").toString();person.presence=presence=="online"?1:presence=="offline"?0:-1;
            person.status=o.value("status").toString();discordFriendList_.push_back(person);
            if(const QImage picture(o.value("avatarFile").toString());!picture.isNull())fixtureAvatars.insert(person.id,picture);
        }
    }
    rebuildFriends();
    for(auto& category:categories_)if(category.id=="friends")for(auto& entry:category.entries)
        if(entry.friendRow && fixtureAvatars.contains(entry.id.mid(15)))entry.artwork=fixtureAvatars.value(entry.id.mid(15));
    for(auto& category:categories_)if(category.id=="game") {
        category.entries.push_back(item("game:download-hub",QObject::tr("Download Games"),"item_tex_plain_folder",full,Action::DownloadHub));
        // The Pending Installers row is reconciled on every content refresh
        // (refreshContent) so a same-session job completion or recovery-manifest
        // discovery surfaces it without a restart; it sits between Download
        // Games and Manage there.
        category.entries.push_back(item("game:manage-hub",QObject::tr("Manage"),"item_tex_plain_folder",full,Action::ManageHub));
    }
    xmb::bootprof::mark("Shell friends+connects");
    refreshReleaseSources();
    xmb::bootprof::mark("Shell refreshReleaseSources");
    QTimer::singleShot(0,this,&Shell::refreshContent);
    QTimer::singleShot(0,this,&Shell::restoreReleaseJobs);
#ifdef XMB_TEST_HOOKS
    // Test-build-only hook (compiled out of release binaries): enqueue a synthetic
    // release job pointing at a literal loopback archive so a scripted run can drive
    // the real download -> extract -> stage -> register -> refresh pipeline with no
    // network. The URL is validated as a literal loopback HTTP endpoint; anything
    // else is refused so the hook can never fetch from a remote host.
    const QString loopbackUrl=qEnvironmentVariable("XMB_PENDING_LOOPBACK_JOB_URL");
    if(!loopbackUrl.isEmpty()) {
        const QUrl url(loopbackUrl);
        const QString host=url.host().toLower();
        const bool loopback=url.isValid() && url.scheme()==QStringLiteral("http") && url.userInfo().isEmpty() &&
            (host==QStringLiteral("127.0.0.1") || host==QStringLiteral("localhost") || host==QStringLiteral("::1"));
        if(loopback) {
            QTimer::singleShot(0,this,[this,loopbackUrl]{
                QString title=qEnvironmentVariable("XMB_PENDING_LOOPBACK_JOB_TITLE");
                if(title.trimmed().isEmpty())title=QStringLiteral("Loopback Game");
                Download candidate; candidate.kind=QStringLiteral("direct"); candidate.uri=loopbackUrl;
                const QString gamesDirectory=QDir(qEnvironmentVariable("XMB_GAME_LIBRARY_ROOT")).filePath(QStringLiteral("XMB Games"));
                enqueueReleaseGame(title,title,QUrl(),QString(),gamesDirectory,QVector<Download>{candidate});
            });
        } else {
            qWarning().noquote()<<"test hook: refusing non-loopback job URL";
        }
    }
#endif
    connect(qApp,&QCoreApplication::aboutToQuit,this,&Shell::stopReleaseJobs);
    connect(&profiles_,&Profiles::changed,this,[this]{rebuildUsers();emit changed();});
    connect(&profiles_,&Profiles::failed,this,[this](const QString& error){showMessage(error,MessageKind::Page);emit changed();});
    xmb::bootprof::mark("Shell profiles connects");
    player_->setAudioOutput(audio_.get());host::followDefaultAudioOutput(audio_.get());player_->setVideoSink(video_.get());
    xmb::bootprof::mark("Shell player wiring");
    musicTap_=std::make_unique<MusicTap>(player_.get());
    xmb::bootprof::mark("Shell MusicTap");
    connect(&preferences_,&Preferences::failed,this,[this](const QString& error){
        // The store reports its reason on this signal and only keeps it in error() for the read/format cases,
        // so the chain records the latest one: a refused value ("The setting value is invalid.") arrives here.
        lastPreferencesError_=error;showMessage(error,MessageKind::Page);emit changed();});
    connect(&preferences_,&Preferences::changed,this,[this]{applyPreferences();emit changed();});
    // The store's documented profile switch (preferences.h). Re-applying the settings here is what makes
    // a user switch a session change rather than an activeId rewrite (BEHAVIOUR-GAP-AUDIT D16): the
    // volume, key tones, theme, slideshow interval and repeat/shuffle all come from the new profile.
    connect(&preferences_,&Preferences::profileChanged,this,[this](const QString& id){
        applyPreferences();
        qInfo().noquote()<<"shell: profile changed to"<<id;
        emit changed();
    });
    connect(&library_,&MediaLibrary::loaded,this,[this](quint64 request,const QString& path,const MediaEntries& files,const QString& error,bool truncated){
        const bool refreshed=directoryRefresh_;directoryRefresh_=false;
        if(request!=scanRequest_ || pages_.isEmpty())return;
        loading_=false;scanRequest_=0;
        qInfo().noquote()<<QStringLiteral("busy: page_busy released (list scan landed) rows=%1 page=\"%2\"")
            .arg(files.size()).arg(QDir::toNativeSeparators(path));
        auto& page=pages_.last();
        const QString previous=page.entries.isEmpty()?QString{}:page.entries[page.selection].id;
        page.directory=path;page.entries.clear();page.selection=0;
        const QString kind=categories_[category_].id;
        // A library's top page leads with Choose Media Folder (audit/FOLDER-BROWSER.md); subfolders do not.
        if(page.libraryRoot)page.entries.push_back(item("choose",tr("Choose Media Folder"),"item_tex_plain_folder","explore_plugin_full",Action::ChooseLibrary));
        for(const auto& file:files) {
            page.entries.push_back(item(file.path,file.title,file.isDirectory?"item_tex_plain_folder":kind=="photo"?"photo_tex_album_pic":kind=="music"?"music_tex_album_pic":"video_tex_album_default","explore_plugin_full",file.isDirectory?Action::Folder:Action::File,file.path));
            auto& entry=page.entries.last();
            entry.detail=file.isDirectory?QString{}:QString::number(file.size/1024)+QStringLiteral(" KB  ")+QChar(0x00B7)+QStringLiteral("  ")+file.modified.toString("yyyy/MM/dd");
            if(entry.id==previous)page.selection=int(page.entries.size())-1;
        }
        // An open page with no rows is the firmware's inline empty state: the line sits in the list's own
        // label column, not in a dialog and not in a status line under the page (D3, frame 14.4 s).
        status_=truncated?"Showing the first 5,000 matching items.":QString{};
        if(!error.isEmpty())showMessage(error,MessageKind::Page);
        else if(files.isEmpty())
            showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
        else clearMessage();
        qInfo()<<"media: directory result"<<files.size()<<"entries; truncated"<<truncated<<"error"<<!error.isEmpty();
        // A rescan of an open media library (F5 / Refresh Directory) is a real library event: the console
        // reports finished library work in the notification pop-up.
        if(refreshed && error.isEmpty())
            notify(tr("%1 Library updated").arg(categories_[category_].title),
                   files.size()==1?tr("1 item"):tr("%1 items").arg(files.size()),
                   kind=="music"?"tex_notification_music":"tex_notification_info");
        emit changed();
    });
    connect(&slideshow_,&QTimer::timeout,this,[this]{stepPhoto(1);});
    connect(player_.get(),&QMediaPlayer::mediaStatusChanged,this,[this](QMediaPlayer::MediaStatus state){
        if(mediaOpen_ && !photoOpen()) {
            loading_=state==QMediaPlayer::LoadingMedia || state==QMediaPlayer::StalledMedia;
            // A saved resume point is applied once the media reports LoadedMedia, not before.
            if(state==QMediaPlayer::LoadedMedia && std::abs(mediaSpeed_-1.0)>0.001 && std::abs(player_->playbackRate()-mediaSpeed_)>0.001)player_->setPlaybackRate(mediaSpeed_);
            if(state==QMediaPlayer::LoadedMedia && resumePending_>0 && !jellyfinQueue_) {
                player_->setPosition(resumePending_);
                qInfo()<<"media: resumed at"<<resumePending_<<"ms";
                resumePending_=0;
            }
            if(state==QMediaPlayer::LoadedMedia && !jellyfinQueue_) {
                const auto tags=player_->metaData();const auto title=tags.value(QMediaMetaData::Title).toString().trimmed();
                const auto artist=tags.value(QMediaMetaData::ContributingArtist).toString().trimmed();
                mediaAlbum_=tags.value(QMediaMetaData::AlbumTitle).toString().trimmed();
                if(!title.isEmpty()){mediaTitle_=artist.isEmpty()?title:title+" - "+artist;mediaTags_[mediaQueue_.currentIndex()]=mediaTitle_;}
            }
            if(state==QMediaPlayer::LoadedMedia)readMediaTags();
            if(state==QMediaPlayer::LoadedMedia) {
                // Sidecar subtitles belong to a local video file: the Video column's own library. Streamed
                // Jellyfin media has no directory of the user's beside it, and a photo never reaches the
                // player, so both clear the state rather than showing a previous file's track.
                // The guard on the path matters: the ffmpeg backend reports LoadedMedia again on every
                // seek (QFFmpegMediaPlayer::setPosition), and re-running discovery there would re-parse
                // the sidecars and forget a refused audio track on each Left/Right.
                const bool local=categories_[category_].id=="video" && !jellyfinQueue_;
                // A Jellyfin item's server subtitle tracks are keyed "jellyfin:<item>" (jellyfin_shell.cpp), so
                // its LoadedMedia leaves them in place instead of clearing them as a path change.
                const QString path=local?player_->source().toLocalFile():
                    (jellyfinQueue_ && subtitleMediaPath_.startsWith(QLatin1String("jellyfin:"))?subtitleMediaPath_:QString{});
                if(path!=subtitleMediaPath_) {
                    prepareSubtitles(path);
                    refreshAudioTracks();
                    // The audio track this file was last played with (media/choices) comes back.
                    if(local) {
                        const auto remembered=recallChoice();
                        if(remembered.audio>=0 && remembered.audio<audioTracks_.size() && remembered.audio!=activeAudioTrack_ && audioTracks_[remembered.audio].switchable)
                            chooseAudioTrack(remembered.audio);
                    }
                }
            }
            if(state==QMediaPlayer::EndOfMedia) {
                clearResumePosition(resumePath_);   // a finished file starts from the beginning next time
                const auto request=mediaRequest_;QTimer::singleShot(0,this,[this,request]{if(request==mediaRequest_ && mediaOpen_ && !photoOpen())advanceMedia(false);});
            }
        }
        emit changed();
    });
    connect(&idle_,&QTimer::timeout,this,[this]{
        // The host power plan must not end the evening in the middle of a film. One place asks for the
        // display-awake hold and drops it again, so every way playback stops is covered.
        // The player's own state decides this, not mediaOpen_: the overlay stays open (paused at 0:00) after a
        // title reaches its end, and holding on that would keep the display awake until Back. A photo slideshow
        // does not hold it, since the XMB is expected to dim over photos.
        const bool playing=mediaOpen_ && !photoOpen() && player_->playbackState()!=QMediaPlayer::StoppedState;
        const bool active=playing || gameRunning() || installerRunning();
        if(active!=sessionHold_)sessionHold_=host::holdDisplayAwake(active);
        const int minutes=preferences_.value("power/idleMinutes").toInt();
        // Never close the XMB while a title it launched is still running.
        if(minutes && !desktopMode_ && !mediaOpen_ && !gameRunning() && !installerRunning() && !QApplication::activeModalWidget() && activity_.elapsed()>=qint64(minutes)*60000)emit requestQuit();
    });
    xmb::bootprof::mark("Shell player+connects");
    activity_.start();idle_.start(1000);applyPreferences();
    xmb::bootprof::mark("Shell applyPreferences");
    if(!preferences_.error().isEmpty())showMessage(preferences_.error(),MessageKind::Page);
    // A damaged (truncated) settings file was moved aside and replaced with defaults: one ordinary notice, no page.
    if(!preferences_.healedBackup().isEmpty())
        notify(assets_.text("explore_plugin_full","msg_setting",QObject::tr("Settings")),QObject::tr("Your settings file was damaged and has been replaced with defaults. The damaged file was kept as %1.").arg(preferences_.healedBackup()),"tex_notification_caution");
    if(!profiles_.error().isEmpty())showMessage(profiles_.error(),MessageKind::Page);
    connect(video_.get(),&QVideoSink::videoFrameChanged,this,[this](const QVideoFrame& frame){emit mediaFrame(frame.toImage());});
    // The text of an embedded subtitle stream, when one is the active choice (appendEmbeddedSubtitles).
    connect(video_.get(),&QVideoSink::subtitleTextChanged,this,[this](const QString& text){
        if(subtitleTrackIndex_<0 || subtitleTrackIndex_>=subtitleTracks_.size() || subtitleTracks_[subtitleTrackIndex_].embedded<0)return;
        embeddedSubtitleText_=text.trimmed();++embeddedCueNumber_;emit changed();
    });
    // A backend may report its embedded streams a moment after LoadedMedia.
    connect(player_.get(),&QMediaPlayer::tracksChanged,this,[this]{
        if(!mediaOpen_ || photoOpen() || jellyfinQueue_ || subtitleMediaPath_.isEmpty())return;
        int before=0;for(const auto& track:subtitleTracks_)if(track.embedded>=0)++before;
        if(player_->subtitleTracks().size()==before)return;
        appendEmbeddedSubtitles();applyEmbeddedSubtitleChoice();refreshPlayerOptions();emit changed();
    });
    connect(player_.get(),&QMediaPlayer::positionChanged,this,[this](qint64 at){if(at>0)mediaFailures_=0;});
    // Embedded cover art can arrive after LoadedMedia on some backends; re-read the page's tags then.
    connect(player_.get(),&QMediaPlayer::metaDataChanged,this,[this]{if(mediaOpen_ && !photoOpen()){readMediaTags();emit changed();}});
    connect(player_.get(),&QMediaPlayer::errorOccurred,this,[this](QMediaPlayer::Error,const QString& error){
        if(!mediaOpen_ || photoOpen())return;
        const auto request=mediaRequest_;
        QTimer::singleShot(0,this,[this,request,error]{if(request==mediaRequest_ && mediaOpen_ && !photoOpen())advanceMedia(true,error);});
    });
    // The notification queue runs on its own monotonic clock so a pop-up expires on real time whatever the
    // render clock or the host frame rate is. 100 ms is fine for a 4 s lifetime and costs nothing idle.
    notificationLog_=qEnvironmentVariableIsSet("XMB_NOTIFY_LOG");
    notificationClock_.start();
    notificationTimer_.setInterval(100);
    connect(&notificationTimer_,&QTimer::timeout,this,&Shell::expireNotifications);
    connect(this,&Shell::changed,this,[this]{
        const auto* current=notification();
        if(titleRunning() && !inGame() && current) {
            if(!notifyOverlay_)notifyOverlay_=std::make_unique<NotifyOverlay>(assets_,fontFamily());
            notifyOverlay_->showNotification(current->title,current->detail,current->icon);
        } else if(notifyOverlay_)notifyOverlay_->hideNotification();
    });
    // Sidecar subtitle work is quiet by default; XMB_SUBTITLE_LOG=1 adds discovery, parse, cue and
    // track-switch lines (audit/SUBTITLES.md). A sidecar this build cannot read is always named, because
    // a file the user put next to the film and that silently does nothing is the report this answers.
    subtitleLog_=qEnvironmentVariableIsSet("XMB_SUBTITLE_LOG");
    // The box's answer row is quiet by default; XMB_DIALOG_LOG=1 names each event (raised, moved, answered,
    // cancelled) so a scripted run can prove which choice it made without reading pixels (audit section 11).
    dialogLog_=qEnvironmentVariableIsSet("XMB_DIALOG_LOG");
    xmb::bootprof::mark("Shell misc connects");
    initJellyfin();
    xmb::bootprof::mark("Shell initJellyfin");
    initSpotify();
    xmb::bootprof::mark("Shell initSpotify");
    initDlna();
    xmb::bootprof::mark("Shell initDlna");
    initTailscale();
    xmb::bootprof::mark("Shell initTailscale");
    initHome();
    xmb::bootprof::mark("Shell initHome");
    initWeather();
    xmb::bootprof::mark("Shell initWeather");
    initPhoneRemote();
    xmb::bootprof::mark("Shell initPhoneRemote");
    initWifi();
    xmb::bootprof::mark("Shell initWifi");
    // The copy/delete busy page's determinate form (SETTINGS-SUBFLOWS 4.3/4.6, DIALOGS-FIRMWARE 15.7):
    // the backend streams done/total and the current file while it runs. A known total flips the page from
    // the indeterminate ring to the progress bar; total <= 0 keeps the ring (the firmware's indeterminate
    // wait). The current file name is published to status_ so the busy line names what is copying.
    connect(&fileOps_,&FileOperations::progress,this,[this](quint64 request,qint64 done,qint64 total,const QString& currentFile){
        if(request!=fileOpsRequest_)return;
        if(total>0) {
            busyProgress_=std::clamp(double(done)/double(total),0.,1.);
            busySpinnerPhase_=-1.;   // determinate: the bar takes over from the ring
        } else {
            busyProgress_=-1.;       // unknown total: stay on the indeterminate ring
        }
        if(!currentFile.isEmpty())
            status_=(fileOpsKind_==QLatin1String("copy")
                ?assets_.text("explore_plugin_full","msg_copying","Copying...")
                :assets_.text("explore_plugin_full","msg_deleting","Deleting..."))
                +QStringLiteral(" ")+currentFile;
        qInfo().noquote()<<QStringLiteral("files: progress #%1 %2/%3").arg(request).arg(done).arg(total)
            <<(currentFile.isEmpty()?QString():QStringLiteral(" %1").arg(currentFile));
        emit changed();
    });
    connect(&fileOps_,&FileOperations::finished,this,[this](quint64 request,bool ok,const QString& message,const QStringList&){
        if(request!=fileOpsRequest_)return;
        fileOpsRequest_=0;loading_=false;status_.clear();
        busyProgress_=-1.;busySpinnerPhase_=-1.;   // the busy page returns to the indeterminate wait form
        const bool copying=fileOpsKind_==QLatin1String("copy");
        qInfo().noquote()<<QStringLiteral("files: finished #%1 kind=%2 ok=%3 %4").arg(request).arg(fileOpsKind_).arg(ok?1:0).arg(message);
        if(ok) {
            if(copying)notify(assets_.text("explore_plugin_full","msg_copied","Copy completed."),message);
            else notify(assets_.text("explore_plugin_full","msg_deleted","Delete completed."),tr("Moved to the Recycle Bin."));
            reloadSaveDataPage();   // a saved-data page has no directory for refreshDirectory() to rescan
            refreshDirectory();
        } else if(copying && message.startsWith(QLatin1String("Not enough free space")))
            showMessage(assets_.text("explore_plugin_full","msg_copy_incomplete","There is not enough free space. The copy operation was not completed."),MessageKind::Page);
        else showMessage(assets_.text("explore_plugin_full",copying?"msg_copy":"msg_del",copying?"Copy":"Delete"),message,MessageKind::Page);
        emit changed();
    });
    // The sign-in surface is this shell's own page, not a modal dialog: openJellyfin() emits
    // requestJellyfinSignIn, which used to reach a QDialog in the view. Connecting it here keeps one sign-in
    // surface and leaves jellyfin_shell.cpp (outside this change's fence) as the owner of the app entry.
    connect(this,&Shell::requestJellyfinSignIn,this,&Shell::openJellyfinSignInPage);
    connect(this,&Shell::jellyfinSignInFinished,this,[this](bool ok,const QString& error){
        if(ok) {
            qInfo()<<"jellyfin: sign-in accepted";
            signInError_.clear();status_.clear();closeJellyfinSignInPage();
            emit changed();
            return;
        }
        // The client's own message, shown on the page instead of a throwaway dialog line.
        signInError_=error.isEmpty()?QObject::tr("Jellyfin sign-in failed."):error;
        status_=signInError_;
        qWarning().noquote()<<"jellyfin: sign-in failed:"<<signInError_;
        refreshJellyfinSignInPage();emit changed();
    });
}
Shell::~Shell(){controllerEnd("shutdown");stopReleaseJobs();host::holdDisplayAwake(false);jellyfinRequest_=0;finishJellyfinPlayback();jellyfin_.signOut();disconnect(&discordFriends_,nullptr,this,nullptr);disconnect(steamArtwork_.get(),nullptr,this,nullptr);}
// --- Notifications --------------------------------------------------------------------------------
// One pop-up on screen at a time; the rest wait in order. The lifetime starts when an entry reaches the
// front, so a burst of events each gets its own 4 s instead of the last one starving the others.
void Shell::notify(const QString& title,const QString& detail,const QString& icon,bool keepInMessages) {
    if(title.isEmpty())return;
    // Per-type suppression: the console keeps /setting/system/notification (friend online / message received)
    // and /setting/system/notificationTrophy (a trophy earned) and its sysconf rows say exactly that. The
    // check sits with the producer in the firmware (basic_plugins.prx's queue has no setting read), so a
    // suppressed notification never reaches the queue and never sounds.
    {
        const bool trophyClass=icon.contains("trophy_");
        const bool messageClass=icon.contains("friend");
        if((trophyClass && !preferences_.value("system/notificationTrophy").toBool()) ||
           (messageClass && !preferences_.value("system/notificationMessages").toBool())) {
            if(notificationLog_)qInfo().noquote()<<"notify: suppressed"<<title<<(trophyClass?"(Trophy Notifications off)":"(Notification Messages off)");
            return;
        }
    }
    static const QStringList firmwareIcons{
        "tex_notification","tex_notification_caution","tex_notification_friend","tex_notification_headset",
        "tex_notification_info","tex_notification_keypad","tex_notification_mediasever","tex_notification_music",
        "tex_notification_psbutton_insensitive","tex_notification_settings","tex_notification_trophy_bronze",
        "tex_notification_trophy_gold","tex_notification_trophy_platinum","tex_notification_trophy_silver"};
    // Accept either the full firmware texture name or just its suffix ("trophy_gold"); anything else falls
    // back to the plain information glyph rather than asking the asset service for a texture that is not there.
    QString texture=icon.trimmed();
    if(!texture.isEmpty() && !texture.startsWith("tex_notification"))
        texture="tex_notification_"+texture;
    if(!firmwareIcons.contains(texture))texture="tex_notification_info";
    // The info bar's message slot counts this application's own events: the same ones the pop-up shows, kept unread
    // until Friends > Message Box > Received is opened. Nothing outside this process ever adds one.
    if(keepInMessages)messageLog_.add(title,detail);
    // Firmware overflow rule (FUN_00008248): once more than 16 are waiting, the oldest WAITING entry is
    // dropped (its owner is told "3"); the pop-up on screen is never the one trimmed.
    notifications_.push_back(Notification{title,detail.isEmpty()?QString{}:detail,texture,0,0,false});
    while(notifications_.size()>1+notificationWaitingLimit) {
        const auto dropped=notifications_.takeAt(1);
        if(notificationLog_)
            qInfo().noquote()<<"notify: drop oldest waiting"<<dropped.title<<"(more than"<<notificationWaitingLimit<<"waiting)";
    }
    if(notificationLog_)
        qInfo().noquote()<<"notify: enqueue"<<title<<(detail.isEmpty()?QString():QString("| ")+detail)
            <<texture<<"queue"<<notifications_.size();
    if(notifications_.size()==1)promoteNotification();
    emit changed();
}
void Shell::promoteNotification() {
    if(notifications_.isEmpty()){notificationTimer_.stop();return;}
    auto& front=notifications_.first();
    // Show phase first; the hold is added (or refused) when the show phase ends, in expireNotifications().
    front.decideAt=notificationClock_.elapsed()+notificationShowMs;
    front.expiresAt=front.decideAt+notificationHoldMs;
    front.decided=false;
    if(!notificationTimer_.isActive())notificationTimer_.start();
    // Firmware: the trophy notification carries sound "snd_trophy" (np_trophy_util.prx builds the
    // descriptor with plugin=system_plugin, sound=snd_trophy; audit/INTERACTION-AUDIO.md section 10).
    if(front.icon.startsWith("tex_notification_trophy_"))
        interactionAudio_.play(InteractionAudio::Cue::Trophy);
    if(notificationLog_)qInfo().noquote()<<"notify: show"<<front.title<<front.icon<<"show"<<notificationShowMs<<"ms + hold"<<notificationHoldMs<<"ms";
}
void Shell::expireNotifications() {
    // Exactly one entry per tick: a queued entry carries no expiry until it reaches the front, so a loop that
    // popped every due entry would drop the whole queue the moment the first one timed out.
    if(notifications_.isEmpty()){notificationTimer_.stop();return;}
    auto& front=notifications_.first();
    // FUN_00004fb8 at the end of the show phase: hold for 3000 ms only when nothing is waiting; with a
    // successor queued the pop-up is hidden immediately and the next one is promoted.
    if(!front.decided && notificationClock_.elapsed()>=front.decideAt) {
        front.decided=true;
        if(notifications_.size()>1) {
            front.expiresAt=front.decideAt;
            if(notificationLog_)qInfo().noquote()<<"notify: no hold,"<<notifications_.size()-1<<"waiting";
        }
    }
    if(notificationClock_.elapsed()<front.expiresAt)return;
    const auto done=notifications_.takeFirst();
    if(notificationLog_)qInfo().noquote()<<"notify: expire"<<done.title;
    if(notifications_.isEmpty())notificationTimer_.stop();
    else promoteNotification();
    emit changed();
}
void Shell::showReceivedMessages() {
    const auto ft=[this](const QString& key,const QString& fallback){return assets_.text("explore_category_friend",key,fallback);};
    const QString title=ft("msg_received_box","Received");
    if(messageLog_.isEmpty()){showMessage(title,ft("msg_error_no_msg","There are no messages."),MessageKind::Page);return;}
    // Reading is what clears the info bar's unread count; the list itself stays for the rest of the session.
    const QString body=messageLog_.receivedText(8);
    if(messageLog_.markAllRead()>0)emit changed();
    showMessage(title,body,MessageKind::Page);
}
qint64 Shell::notificationRemainingMs() const {
    if(notifications_.isEmpty())return 0;
    return std::max<qint64>(0,notifications_.first().expiresAt-notificationClock_.elapsed());
}
const QVector<Entry>& Shell::entries()const {return pages_.isEmpty()?categories_[category_].entries:pages_.last().entries;}
const QVector<Entry>& Shell::entriesAt(int depth)const {return depth==0?categories_[category_].entries:pages_.at(depth-1).entries;}
int Shell::selectionAt(int depth)const {return depth==0?selections_[category_]:pages_.at(depth-1).selection;}
// --- Message surfaces ------------------------------------------------------------------------------
// There is no dialog RCO to read a layout from (audit/DIALOGS-FIRMWARE.md section 1): msgdialog_plugin
// holds two objects and every plane, label and button of a message box is created by vsh.elf. So the
// shell owns the *kind* of surface and its text, and View draws the measured layout for that kind.
// The firmware strings for an empty list come from explore_plugin_full's own msg_error_* family; the
// English text is only the fallback for a dev_flash that cannot be read.
void Shell::showMessage(const QString& text,MessageKind kind) {
    message_=text;messageKind_=kind;messageActions_.clear();messageAccept_=nullptr;
    // A message never inherits an answer row: only showConfirm raises the two-choice box, so every other
    // surface (and an information-only Box) has no answer to move or confirm.
    messageBoxChoices_=false;messageBoxChoice_=BoxChoice::No;
}
void Shell::showMessage(const QString& title,const QString& body,MessageKind kind) {
    showMessage(body.isEmpty()?title:title+"\n\n"+body,kind);
}
void Shell::showConfirm(const QString& title,const QString& body,std::function<void()> accepted) {
    showMessage(title,body,MessageKind::Box);
    // The frame's box starts on No (the non-destructive answer), and the pair is live from here: Left/Right
    // move it, Cross confirms it, Circle cancels (audit/DIALOGS-FIRMWARE.md section 11).
    messageBoxChoices_=true;messageBoxChoice_=BoxChoice::No;
    messageAccept_=std::move(accepted);
    if(dialogLog_)qInfo().noquote()<<"dialog: box show choices=yes choice=no";
}
void Shell::showErrorPage(const QString& title,const QString& cause,const QStringList& actions) {
    interactionAudio_.play(InteractionAudio::Cue::Error);
    showMessage(title,cause,MessageKind::ErrorCode);
    messageActions_=actions;
}
void Shell::clearMessage() {
    message_.clear();messageKind_=MessageKind::None;messageActions_.clear();messageAccept_=nullptr;
    messageBoxChoices_=false;messageBoxChoice_=BoxChoice::No;
}
int Shell::boxChoice() const {
    return messageKind_==MessageKind::Box && messageBoxChoices_?int(messageBoxChoice_):-1;
}
int Shell::boxChoiceSlot() const {
    return messageKind_==MessageKind::Box && messageBoxChoices_?
        (messageBoxChoice_==BoxChoice::Yes?0:1):-1;
}
void Shell::horizontal(int delta) {
    if(delta && setupCaptureInput(delta<0?assets_.text("bdp_plugin","msg_left",QStringLiteral("Left")):assets_.text("bdp_plugin","msg_right",QStringLiteral("Right"))))return;   // D8 pad test
    touch();if(!delta)return;
    columnSink_=0;
    if(!message_.isEmpty()) {
        // A confirm box is the one message with a horizontal choice row: Left/Right (the keyboard's and the
        // pad's, both already routed through here) move the answer with the XMB's own snd_cursor. Every other
        // surface ignores a horizontal press exactly as before, and a Box with no answers has nothing to move.
        // The frame draws Yes on the left and No on the right, and there are exactly two answers, so one step
        // lands on the other one from either side; the model's 0 = No / 1 = Yes order is what the getters expose
        // and what Cross commits, not a screen position. Whether the console clamps at an end instead of
        // wrapping is unproven (no local burst shows this box's D-pad), so the wrap is a stated native choice.
        if(messageKind_==MessageKind::Box && messageBoxChoices_) {
            messageBoxChoice_=messageBoxChoice_==BoxChoice::No?BoxChoice::Yes:BoxChoice::No;
            if(dialogLog_)qInfo().noquote()<<"dialog: box move choice="
                <<(messageBoxChoice_==BoxChoice::Yes?"yes":"no");
            interactionAudio_.play(InteractionAudio::Cue::Move);
            emit changed();
        }
        return;
    }
    if(mediaOpen_) {
        if(categories_[category_].id=="photo") {
            stepPhoto(delta);
        } else seekMedia(qint64(delta)*10000);
        return;
    }
    if(!pages_.isEmpty())return;
    // A busy console does not treat Left/Right as a cancel (FIDELITY-BEHAVIOUR N11: the earlier build
    // cancelled the scan here and cleared the status line, an escape the console does not document). The
    // scan keeps running and the page lands; Circle is still the way off the page.
    if(busy()) {
        qInfo().noquote()<<"busy: navigation refused (Left/Right at the root) while a list loads";
        return;
    }
    if(loggedOut_)return;   // P3: the login column is the only column (category_user_login.xml)
    const int previous=category_;category_=std::clamp(category_+delta,0,int(categories_.size())-1);
    if(previous!=category_ && categories_[category_].id=="friends" && discordFriends_.signedIn() && !diagnostics::safeMode()
       && (!friendsAge_.isValid() || friendsAge_.elapsed()>30000))refreshDiscordFriends();
    if(previous!=category_)interactionAudio_.play(InteractionAudio::Cue::Move);emit changed();
}
void Shell::vertical(int delta) {
    if(delta && setupCaptureInput(delta<0?QStringLiteral("Up"):QStringLiteral("Down")))return;   // D8 pad test
    touch();
    if(mediaOpen_) {
        // Photo viewer, Up/Down (BEHAVIOUR-GAP-AUDIT A32; MEDIA-PANELS-FIRMWARE 6.2). The console's photo
        // viewer gives Up/Down/Left/Right the four cursor buttons - "Move the image to display any hidden
        // portions ... when Display Mode is set to Zoom" (the console's own photo control-panel page) - and
        // Previous/Next and Rotate Left/Right are separate panel entries, not a d-pad binding. The view
        // pans an overflowing image before it ever reaches this call (View::pollController's
        // photoViewport_.canPan() branch); an image that fits has nothing hidden, so an Up/Down press
        // changes nothing. It is deliberately not a 90-degree rotation any more: rotatePhoto() owns that.
        if(photoOpen())qInfo().noquote()<<"photo: Up/Down are the viewer's pan cursor; nothing to pan (no rotation)";
        return;
    }
    if(!message_.isEmpty() || busy()) {
        // The busy state blocks list actions (DIALOGS-FIRMWARE 2.8; FIDELITY-BEHAVIOUR N10).
        if(busy() && message_.isEmpty())qInfo().noquote()<<"busy: navigation refused (Up/Down) while a list loads";
        return;
    }
    const int previous=selection();
    const int n=int(entries().size());
    if(n>0) {
        int target=int(std::clamp(qint64(previous)+qint64(delta),qint64(0),qint64(n-1)));
        // Section headings are not selectable: step over them in the same direction.
        int guard=0;
        while(target!=previous && entries()[target].sectionHeader && guard<n) {
            target=int(std::clamp(qint64(target)+qint64(delta),qint64(0),qint64(n-1)));
            ++guard;
        }
        if(entries()[target].sectionHeader)target=previous;   // no real row that way: stay put
        currentSelection()=target;
    }
    if(previous!=selection()){columnSink_=0;interactionAudio_.play(InteractionAudio::Cue::Move);emit changed();}
    else emit changed();
}
void Shell::activate() {
    if(setupCaptureInput(QStringLiteral("Cross / Enter")))return;   // D8 pad test
    touch();
    // A modal box's confirm is its own path: TRACED 0x00341870 plays snd_decide (Cue::Confirm) when the
    // box's confirm button is pressed and then hides the label and the button. The other four kinds are
    // dismissed, not confirmed; the firmware cue for that is UNPROVEN, so they keep this build's
    // snd_system_ok acknowledgement (Cue::Accept).
    if(messageKind_==MessageKind::Box) {
        auto accepted=std::move(messageAccept_);
        // Cross/Enter confirms the focused answer. Yes runs the box's action and closes; No closes without it.
        // A Box raised with no answers (showMessage(..., MessageKind::Box)) has nothing to confirm, so it keeps
        // the single-action path every Box had before the choice model: cross dismisses and runs whatever the
        // message carries, if anything. The cue is snd_decide either way - the frame's footer names Enter as the
        // box's confirm button, whichever answer it commits.
        const bool commit=!messageBoxChoices_ || messageBoxChoice_==BoxChoice::Yes;
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        if(dialogLog_)qInfo().noquote()<<"dialog: box enter choice="
            <<(messageBoxChoices_?(messageBoxChoice_==BoxChoice::Yes?"yes":"no"):"none")
            <<"commit="<<(commit?1:0);
        clearMessage();
        if(commit && accepted)accepted();
        else if(steamPrompt_)steamSwitchCancel(QStringLiteral("No on the prompt"));
        else if(settingsWrite_.stage==WriteStage::Ask)cancelSettingWrite(QStringLiteral("No on the ask page"));
        emit changed();
        return;
    }
    if(!message_.isEmpty()){interactionAudio_.play(InteractionAudio::Cue::Accept);clearMessage();
        // Cross on a result page returns to the row list (the console's *_finish page does the same): the band
        // the write came from is popped here, and the parent page's focused row re-reads its value.
        if(settingsWrite_.stage==WriteStage::FinishOk || settingsWrite_.stage==WriteStage::FinishFailed)finishSettingWrite();
        emit changed();return;}
    if(mediaOpen_){if(nextOffer_.active){playNextOffer();return;}togglePlayback();return;}
    if(entries().isEmpty() || busy()) {
        if(busy())qInfo().noquote()<<"busy: action refused (Cross) while a list loads";
        return;
    }
    const auto entry=entries()[selection()];
    // Multi-select marking (BEHAVIOUR-GAPS 5): while the mode is on, Cross marks the focused local file
    // instead of activating it; Triangle is the decide menu, Circle leaves the mode.
    if(multiSelect_) { toggleMarked(entry); return; }
    // Committing a value is the firmware's module-action path: snd_system_ok when the action completes
    // (explore_plugin.prx FUN_00030954 / FUN_00062e6c). SetSetting is silent here and plays Cue::Accept
    // after its write below (audit/INTERACTION-AUDIO.md section 10).
    const bool realTrophyOrData=(entry.id==QLatin1String("trophy") && hddHasTrophies_)
            || (entry.id==QLatin1String("data") && hddHasGameData_);
    if(entry.action!=Action::SetSetting)
        interactionAudio_.play(realTrophyOrData?InteractionAudio::Cue::Confirm
            :entry.action==Action::Unavailable?InteractionAudio::Cue::Error
            :entry.action==Action::SettingChoices?InteractionAudio::Cue::Options
            :InteractionAudio::Cue::Confirm);
    // In-game XMB: an operation that needs the game's resources is refused with the firmware's quit offer
    // (explore_plugin_full msg_need_quit_game_to_operate_ask, TRACED; the set of operations that trigger it is
    // INFERRED: starting another title, media playback, a browser or store hand-off).
    if(inGame_ && titleRunning()) {
        switch(entry.action) {
        case Action::Launch:case Action::LaunchSteam:case Action::LaunchApp:case Action::File:case Action::OpenUrl:
        case Action::SteamStoreBrowse:case Action::JellyfinPlay:
            showConfirm(assets_.text("explore_category_game","msg_need_quit_game_to_operate_ask",
                assets_.text("explore_category_game","msg_need_quit_game_to_operate_ask",QStringLiteral("To perform this operation, you must quit the game.\nDo you want to quit the game now?"))).replace(QStringLiteral("\\n"),QStringLiteral("\n")),
                QString(),[this]{quitRunningTitle();});
            emit changed();
            return;
        default:break;
        }
    }
    // D6: safe mode starts no network client. The rows stay (the columns look the same) and say why they do nothing.
    if(diagnostics::safeMode()) {
        bool network=false;
        switch(entry.action) {
        case Action::JellyfinApp:case Action::JellyfinFolder:case Action::JellyfinPlay:case Action::JellyfinMore:case Action::JellyfinSearch:
        case Action::JellyfinMusicApp:case Action::JellyfinMusicNode:
        case Action::JellyfinSetup:case Action::JellyfinSetupCheck:case Action::JellyfinSetupFind:case Action::JellyfinSetupPick:
        case Action::SpotifyApp:case Action::SpotifySignIn:case Action::SpotifySignOut:case Action::SpotifyNowPlaying:
        case Action::SpotifyLiked:case Action::SpotifyPlaylist:case Action::SpotifyTrack:case Action::SpotifyDevice:
        case Action::DlnaScan:case Action::DlnaServer:case Action::DlnaFolder:case Action::DlnaPhoto:
        case Action::TailscaleApp:case Action::TailscaleToggle:case Action::TailscaleExitNodes:case Action::TailscaleExitNode:case Action::TailscalePeer:
        case Action::WolApp:case Action::WolWake:case Action::WolAddPage:case Action::WolAdd:
        case Action::HaApp:case Action::HaGroup:case Action::HaEntity:
        case Action::WeatherApp:case Action::WeatherUnits:case Action::SteamStoreBrowse:case Action::SteamStoreSection:case Action::Seerr:
            network=true;break;
        default:break;
        }
        if(network) {
            qInfo().noquote()<<"safe mode: network action refused:"<<entry.title;
            showMessage(entry.title,QObject::tr("Not available in safe mode. Restart the XMB normally to use it."),MessageKind::Page);
            emit changed();
            return;
        }
    }
        switch(entry.action) {
    case Action::QuitGame:requestQuitGame();break;
    case Action::EnterText:requestEnterText();break;
    case Action::GameManual:
        // seg_manual opens the running title's manual through the game_plugin `manual` module action (TRACED,
        // category_game.xml:397-409). A PC title has no manual source the XMB can reach.
        showMessage(entry.title,QObject::tr("No manual is available for this title."),MessageKind::Page);
        break;
    case Action::SettingsPage:openSettings(entry.value);break;
    case Action::SaveData:openSaveData(entry.value);break;
    case Action::TrophySet:openTrophySet(entry.value);break;
    case Action::SettingChoices:openChoices(entry.setting,entry.title);break;
    case Action::SetSetting:
        // The two file pickers that live inside the Theme and Background lists (`Install` and `Select
        // Wallpaper`): their items carry a sentinel value no bounded Preferences key accepts, so Cross opens the
        // file picker page instead of starting a write. The rows are ordinary SetSetting rows of a
        // choice band, so nothing about the band's own class changes.
        if(entry.option.toString()==QLatin1String(kThemePickerValue)) {
            qInfo().noquote()<<"settings: theme picker row -> in-XMB .p3t file picker (Install, appearance/theme band)";
            openFilePicker(QStringLiteral("theme"),true);break;
        }
        if(entry.option.toString()==QLatin1String(kWallpaperPickerValue)) {
            qInfo().noquote()<<"settings: wallpaper picker row -> in-XMB image file picker (Select Wallpaper, appearance/background band)";
            openFilePicker(QStringLiteral("wallpaper"),true);break;
        }
        // A picker row writes nothing yet, so it has no chain: a Background row that needs a file asks the
        // view for one (the in-XMB file picker's choice comes back through chooseWallpaper()).
        if(entry.setting=="appearance/background" && entry.option.toInt()==2 && wallpaper().isEmpty() && theme_.background.isNull() && theme_.sceneBytes.isEmpty()){openFilePicker(QStringLiteral("wallpaper"),true);break;}
        // Every other write now runs the console's chain (ask -> [proceed] -> finish) instead of committing
        // and popping in one frame (FIDELITY-BEHAVIOUR I77). beginSettingWrite() decides the stages per row
        // class and names the evidence for each.
        beginSettingWrite(entry);
        break;
    case Action::EditName:emit requestSystemName(preferences_.value("system/name").toString());break;
    case Action::CreateUser:emit requestNewUser();break;
    case Action::TurnOffSystem:
        // The Users column's own row asks on the wallpaper, not on the PS-hold menu's black screen: the 4.93
        // firmware (RPCS3 capture, parity sweep 6b) shows "Do you want to turn off the system?" with Yes focused
        // and No beside it, the Enter/Back legend under the rules. Unlike the other boxes this one starts on Yes.
        // The confirmed branch is still the one psConfirmOff_ path main.cpp's requestQuit handler reads.
        showConfirm(assets_.text("explore_plugin_full","msg_turnoff_system_ask",QObject::tr("Do you want to turn off the system?")),QString(),[this]{
            psConfirmOff_=true;
            emit requestQuit();
            psConfirmOff_=false;
        });
        messageBoxChoice_=BoxChoice::Yes;
        emit changed();break;
    case Action::RestartSystem:
        showConfirm(QObject::tr("Do you want to restart the system?"),QString(),[this]{
            qInfo().noquote()<<"power: Restart System confirmed";
            runPowerAction(QObject::tr("Restarting the system")+QChar(0x2026),QObject::tr("Restart System"),false,[](QString* error){return requestRestart(error);});
        });
        emit changed();break;
    case Action::SleepSystem:
        showConfirm(QObject::tr("Do you want to put the system to sleep?"),QString(),[this]{
            qInfo().noquote()<<"power: Sleep confirmed";
            runPowerAction(QObject::tr("Going to sleep")+QChar(0x2026),QObject::tr("Sleep"),true,[](QString* error){return requestSleep(false,error);});
        });
        emit changed();break;
    case Action::SwitchToDesktop:
        showConfirm(QObject::tr("Do you want to switch to the desktop?"),QString(),[this]{
            qInfo().noquote()<<"power: Switch to Desktop confirmed";
            emit requestDesktop();
        });
        emit changed();break;
    case Action::ExitToDesktop:
        showConfirm(QObject::tr("Do you want to exit the XMB to the desktop?"),QString(),[this]{
            qInfo().noquote()<<"power: Exit to Desktop confirmed";
            emit requestExitToDesktop();
        });
        emit changed();break;
    case Action::SelectUser: {
        // D16 (BEHAVIOUR-GAP-AUDIT): selecting a user switches the whole session - that user's settings,
        // libraries, friends and trophies - not just the id in profiles.json. The settings store's
        // documented switch (Preferences::setProfile, preferences.h) is the only way the active profile
        // changes, so it is called here; rewriting profiles.json's activeId alone left every setting and
        // every library/... path resolving against the previous user.
        const QString id=entry.value;
        if(id.isEmpty())break;
        const QString previous=profiles_.activeId();
        // The resolved values of the user being left, read before the switch, so the log line below is
        // the before/after pair rather than a single number either side could be mistaken for.
        const int previousVolume=preferences_.value("audio/volume").toInt();
        const QString previousLibrary=preferences_.value("library/video").toString();
        if(!profiles_.select(id))break;              // failed() already raised the store's own reason
        if(!preferences_.setProfile(id)) {
            // The settings store refused (a read-only or full data directory): put the user record back
            // so profiles.json and preferences.json still name the same user, and keep the session as it
            // was. Preferences::failed already raised the page.
            if(!previous.isEmpty())profiles_.select(previous);
            break;
        }
        // Nothing of the previous user's surface may survive a switch: the console reloads that user's
        // XMB. Playback ends, pages/panels/messages close, and the columns and settings are rebuilt
        // against the new profile's values. rebuildUsers() also runs through Profiles::changed; it is
        // called again because selecting the already-active user emits nothing.
        // P3: from the logged-out login column this is Log In - the same switch, then the full XMB returns.
        const bool loggingIn=loggedOut_;
        loggedOut_=false;loginCategories_.clear();
        endUserSurfaces();
        if(loggingIn)qInfo().noquote()<<"profiles: logged in as"<<id;
        playlists_.open(dataDirectory_,id);
        applyPreferences();
        rebuildUsers();
        refreshContent();
        // The switch line carries the resolved per-profile values on both sides, so a scripted run shows
        // that the settings and the library path really changed user (not only activeId).
        qInfo().noquote()<<"shell: user switched from"<<previous
            <<"volume="<<previousVolume
            <<"library/video="<<QDir::toNativeSeparators(previousLibrary)
            <<"to"<<id
            <<"volume="<<preferences_.value("audio/volume").toInt()
            <<"library/video="<<QDir::toNativeSeparators(preferences_.value("library/video").toString())
            <<"library/photo="<<QDir::toNativeSeparators(preferences_.value("library/photo").toString());
        emit changed();
        break;
    }
    case Action::Wallpaper:openFilePicker(QStringLiteral("wallpaper"));break;
    case Action::Theme:openFilePicker(QStringLiteral("theme"));break;
    case Action::Information: {
        // System Information, the connection status list and the output pages are D5 information pages:
        // the same titled frame with Key: value rows, no dialog chrome (audit/DIALOGS-FIRMWARE.md 2.5).
        // A settings row's own page comes from settings_menu's builder: the host layer's page where it has
        // one (host::rowDetail), otherwise the row's firmware explanation plus the host fact that leaves its
        // value column empty. The three host: payloads keep their measured depth-2 table shape (dialogs.cpp
        // reads the payload, not the text).
        const host::Label label=[this](const QString& id,const QString& fallback){return assets_.text("sysconf_plugin",id,fallback);};
        QString body;
        // The console answers the two network rows with the firmware's own D4 message page, not a report:
        // page-network-connection-settings.png carries the heading msg_internet_connect_test and the body
        // "Please wait..." on the page class's rule pair, while this build drew the D5 info page there
        // (FIDELITY-SURFACES 14.5). The live report stays reachable from the status-list row, which is the
        // row the console shows it on (
        // [TRACED: the page class, both strings, the two row ids. FIT: none.]
        if(entry.value=="host:network" && (entry.id=="net_internet_setting" || entry.id=="net_internet_test")) {
            showMessage(assets_.text("sysconf_plugin","msg_internet_connect_test","Internet Connection Test"),
                        assets_.text("sysconf_plugin","msg_wait","Please wait..."),MessageKind::Page);
            break;
        }
        // Internet Connection Settings opens on the firmware's own first page of the wizard: the row's title over
        // sysconf_plugin msg_internetsetting_disconnect_ask ("Adjust settings for connection to the Internet." / "If
        // making a wired connection, you must have an Ethernet cable connected."), parity
        // page-network-connection-settings. The wizard behind it writes the console's own network configuration,
        // which this build does not do, so the page ends there; the host's addressing report stays on the
        // Settings and Connection Status List row.
        if(entry.id==QLatin1String("net_internet_setting")) {
            showMessage(assets_.text("sysconf_plugin","msg_internet_connect_setting",entry.title),
                        assets_.text("sysconf_plugin","msg_internetsetting_disconnect_ask",
                            "Adjust settings for connection to the Internet.\nIf making a wired connection, you must have an Ethernet cable connected."),
                        MessageKind::Page);
            break;
        }
        if(entry.value=="host:network")body=host::networkStatus(label);
        else if(entry.value=="host:display")body=host::displayOutput();
        else if(entry.value=="host:audio")body=host::audioOutput();
        else if(!entry.settingsPage.isEmpty())
            body=settingsRowBody(entry,assets_,renderer_,preferences_.value("system/name").toString());
        if(entry.container==QLatin1String("explore_category_friend") && entry.id==QLatin1String("received")){showReceivedMessages();break;}
        if(body.isEmpty())
            body=entry.value.isEmpty()?host::systemInformation(renderer_,label,preferences_.value("system/name").toString()):entry.value;
        // A one-line answer (the empty states "No players were found." and "No persons have been added.") would
        // become the heading of an otherwise blank information page; it is shown as the row's own message page.
        if(!body.contains(QLatin1Char('\n')) && !entry.title.isEmpty())showMessage(entry.title,body,MessageKind::Page);
        else showMessage(body,MessageKind::Info);
        break;
    }
    case Action::Library: {
        // The Video column's Continue Watching row: a page built from this shell's own resume points, not a
        // folder on disk. Keyed by id rather than by a new Action member, so every existing switch over the
        // action enum (labels, kinds, the information page) keeps its meaning.
        if(entry.id=="continue"){openContinueWatching();break;}
        const auto path=preferences_.value("library/"+categories_[category_].id).toString();
        if(!path.isEmpty())openDirectory(path,true);else openFolderBrowser();break;
    }
    case Action::ChooseLibrary:openFolderBrowser();break;   // the first row of a library page
    case Action::BrowseOpen:case Action::BrowseUse:case Action::BrowseFile:activateBrowse(entry);break;
    case Action::PhotoGallery:emit requestPhotoGallery();break;
    case Action::Folder:openDirectory(entry.value);break;
    case Action::File:openFile(entry);break;
    case Action::ImportSource:
        emit requestJellyfinFieldEdit(QStringLiteral("release:url"),tr("Import Source URL"),{},false);break;
    case Action::ReleaseFolder:
        if(entry.id==QStringLiteral("game:sources"))openHydraSources();
        else if(entry.id.startsWith(QStringLiteral("hydra:source:")))openHydraSource(entry.value,entry.title);
        else openReleaseSource(entry.value);
        break;
    case Action::ReleaseDownload:activateRelease(entry);break;
    case Action::DownloadManager:openDownloadManager();break;
    case Action::DebridToken:editDebridToken();break;
    case Action::ApiKeyPage:if(entry.value.isEmpty())openApiKeys();else openApiKey(entry.value);break;
    case Action::ApiKeyEnter:editApiKey(entry.value);break;
    case Action::ApiKeyClear:confirmClearApiKey(entry.value);break;
    case Action::FlareSolverrUrl:editFlareSolverrUrl();break;
    case Action::BrowseGames:openBrowseGames();break;
    case Action::BrowseGenres:openBrowseGenres();break;
    case Action::DownloadHub:openDownloadHub();break;
    case Action::ManageHub:openManageHub();break;
    case Action::PendingInstallers:openPendingInstallers();break;
    case Action::PendingInstaller:openPendingInstaller(entry.value);break;
    case Action::InstallPendingInstaller:{ const auto parts=entry.value.split(QLatin1Char('|')); if(parts.size()==2)installPendingInstaller(parts[0],parts[1]); break; }
    case Action::VerifyPendingInstaller:{const auto parts=entry.value.split(QLatin1Char('|'));verifyPendingInstaller(parts.value(0),parts.value(1));break;}
    case Action::InstallPendingInstallerVisible:{ const auto parts=entry.value.split(QLatin1Char('|')); if(parts.size()==2)installPendingInstallerVisible(parts[0],parts[1]); break; }
    case Action::InstallerClose:installerClosePressed();break;
    case Action::SearchGames:openGameSearch(entry.value);break;
    case Action::GameSearchResult:pickGameResult(entry.value.toInt());break;
    case Action::GameGenrePick:openGenre(entry.value);break;
    case Action::GameDetailsDownload:
        if(!pages_.isEmpty() && pages_.last().gameDetails && !pages_.last().downloadResults.isEmpty())openGameSourcesResolved(pages_.last().downloadResults.first());
        break;
    case Action::GameSourcePick:pickGameSource(entry.value);break;
    case Action::GameRetry:retryHydraPage();break;
    case Action::GameDownloadConfirm:confirmGameDownload();break;
    case Action::GameDownloadDrive:completeGameDownload(entry.value);break;
    case Action::PlaylistFolder:openPlaylists(categories_[category_].id);break;
    case Action::CreatePlaylist:
        if(playlists_.list(entry.value).size()>=PlaylistStore::MaximumPlaylists)showPlaylistResult(PlaylistStore::Result::TooManyPlaylists);
        else emit requestPlaylistName(entry.value);
        break;
    case Action::Playlist:openPlaylist(entry.value);break;
    // A title starts after the console's game boot (coldboot.h GameBoot); web, service and media entries do not. While
    // a title already runs there is nothing to boot: startTracked answers with its own message at once.
    case Action::Launch:
        if(gameRunning())launch(entry);
        else GameBoot::begin([this,entry]{coverLaunch(entry.title,false,[this,entry]{launch(entry);return runningTitlePid()!=0;});});
        break;
    case Action::LaunchSteam:
        // Open again on the title that is already launching or running (a held or repeated key after the game boot): not a second launch.
        // A launch still waiting for the Steam client counts too: each repeated Cross replayed the game-boot animation.
        if((!steamGameId_.isEmpty() && steamGameId_==entry.value) || steamLaunchPending_){qInfo().noquote()<<"launch: ignored Open on"<<entry.title<<"- it is already launching or running";break;}
        if(gameRunning())startSteamTracked(entry.value,entry.title);
        else commitSteamLaunch(entry);
        break;
    case Action::SteamFolder:openSteamFolder(entry.value);break;
    case Action::SteamDownloads:openSteamDownloads(entry.value==QLatin1String("seerr"));break;
    case Action::ReleaseGameJob:activateReleaseJob(entry);break;
    case Action::SteamHub: {
        // The folded Steam hub: Store plus All Games, one level under the Game column's Steam folder.
        Page page;page.title=QObject::tr("Steam");
        {
            auto e=item("steam-store",QObject::tr("Steam Store"),"item_tex_ps_store","explore_plugin_full",
                Action::SteamStoreBrowse,QString());
            e.detail=QObject::tr("Browse and install");e.artwork=serviceIcons::steam(steamRoot_);e.iconSized=true;
            page.entries.push_back(std::move(e));
        }
        const int steamTitles=steamTitleCount();
        if(steamTitles>0) {
            auto e=item("steam-folder-all-games",QObject::tr("All Games"),"item_tex_plain_folder",
                "explore_plugin_full",Action::SteamFolder,"all");
            e.detail=QString::number(steamTitles);e.artwork=serviceIcons::steam(steamRoot_);e.iconSized=true;
            // The keyless list is smaller than the account's purchases: say where it comes from (steam_keyless.h).
            if(const QString source=steamLibrarySourceText();!source.isEmpty())e.detail=source;
            page.entries.push_back(std::move(e));
        }
        const QSet<QString> hiddenIds=steamHiddenAppIds(baseCollections_);
        const int visibleInstalled=int(std::count_if(steamInstalled_.games.cbegin(),steamInstalled_.games.cend(),
            [&](const SteamGame& game){return !hiddenIds.contains(game.appId);}));
        if(visibleInstalled>0) {
            auto e=item("steam-folder-installed",QObject::tr("Installed Games"),"item_tex_plain_folder",
                "explore_plugin_full",Action::SteamFolder,"installed");
            e.detail=QString::number(visibleInstalled);e.artwork=serviceIcons::steam(steamRoot_);e.iconSized=true;
            page.entries.push_back(std::move(e));
        }
        {
            auto e=item("steam-store-search",QObject::tr("Search Steam Store"),"item_tex_ps_store",
                "explore_plugin_full",Action::SteamStoreSearch,QString());
            e.detail=QObject::tr("Search Valve's storefront by title");e.artwork=glyphs::search();e.iconSized=!e.artwork.isNull();
            page.entries.push_back(std::move(e));
        }
        {
            auto e=item("steam-downloads",assets_.text("explore_plugin_full","msg_download_control",QObject::tr("Download Management")),"tex_dl_manage",
                "explore_category_network",Action::SteamDownloads,QString());
            const int activeDl=int(watchedSteamDownloads_.size());
            e.detail=activeDl>0?QObject::tr("%1 active or queued").arg(activeDl):QObject::tr("Steam and SteamCMD download queue");
            e.artwork=glyphs::download();e.iconSized=!e.artwork.isNull();
            page.entries.push_back(std::move(e));
        }
        // Steam's health, once, here (R-D1). Left out where the live Steam records are switched off for captures.
        if(qEnvironmentVariable("XMB_STEAM_ACTIVITY")!=QLatin1String("0") && !steamFake()) {
            const QString health=steamHealthText(steamHealthNow(),steamPersona_);
            auto e=item("steam-health",QObject::tr("Steam Status"),"item_tex_plain_folder","explore_plugin_full",
                Action::Information,QObject::tr("Steam Status")+QStringLiteral("\n\n")+QObject::tr("Status: %1").arg(health));
            e.detail=health;e.artwork=serviceIcons::steam(steamRoot_);e.iconSized=true;
            page.entries.push_back(std::move(e));
        }
        pages_.push_back(std::move(page));
        emit changed();
        break;
    }
    case Action::SteamStoreSearch:
        emit requestJellyfinFieldEdit(QStringLiteral("steamstore:search"),QObject::tr("Search Steam Store"),steamStoreSearchTerm_,false);
        break;
    case Action::SteamStoreBrowse: {
        // Sections first: no request until a section is chosen, so opening the store is instant.
        Page page;page.title=QObject::tr("Steam Store");
        const auto section=[&](const QString& id,const QString& title,const QString& detail){
            auto e=item("store-section:"+id,title,"item_tex_plain_folder","explore_plugin_full",
                Action::SteamStoreSection,id);
            e.detail=detail;page.entries.push_back(std::move(e));
        };
        section("top_sellers",QObject::tr("Top Sellers"),QObject::tr("What sells most right now"));
        section("new_releases",QObject::tr("New Releases"),QObject::tr("Just released"));
        section("specials",QObject::tr("Specials"),QObject::tr("Discounted games"));
        pages_.push_back(std::move(page));
        emit changed();
        break;
    }
    case Action::SteamStoreSection:steamStore_.featured(entry.value);break;
    case Action::InstallSteam: {
        if(entry.id.startsWith(QLatin1String("store:"))) {
            openSteamStoreItemPage(entry.value,entry.title,entry.detail);
            break;
        }
        // The running Steam client installs through its console command with no install dialog to answer
        // (audit/STEAM-CONTROLLER-INSTALL-DESIGN-2026-11-29.md) and without kicking an active client session;
        // SteamCMD is the fallback when the client is signed out/absent. XMB_STEAM_INSTALL_URL=1 forces the URI hand-off.
        const QString steamExe=steamRoot_.isEmpty()?QString{}:QDir(steamRoot_).filePath(QStringLiteral("steam.exe"));
        const bool haveClientExe=qEnvironmentVariable("XMB_STEAM_INSTALL_URL")!=QLatin1String("1")
            && !steamExe.isEmpty() && QFileInfo(steamExe).isFile();
        if(haveClientExe && (steamhide::readClientState(steamRegistryKeyPath()).signedIn() || !steamCmdReady())) {
            startSteamClientDownload(entry.value,entry.title,false);
            bool ok=false;
            const int delay=qEnvironmentVariableIntValue("XMB_INSTALL_REFRESH_MS",&ok);
            QTimer::singleShot(ok && delay>0 ? delay : 120000,this,&Shell::refreshContent);
            break;
        }
        if(steamCmdReady() && steamcmd::validAppId(entry.value)){steamCmdStartJob(entry.value,entry.title,0);break;}
        if(!QDesktopServices::openUrl(QUrl(SteamOwned::installUrl(entry.value))))
            showMessage(entry.title,"Steam could not be asked to install this game.",MessageKind::Page);
        else {
            // Picking up a finished download: rescan once after a while so the row moves from the
            // Not Installed folder to a launchable inline title without a manual F5. The delay can
            // be shortened with XMB_INSTALL_REFRESH_MS for scripted checks.
            bool ok=false;
            const int delay=qEnvironmentVariableIntValue("XMB_INSTALL_REFRESH_MS",&ok);
            QTimer::singleShot(ok && delay>0 ? delay : 120000,this,&Shell::refreshContent);
        }
        break;
    }
    case Action::LaunchApp: {
        const auto app=std::find_if(contentApps_.cbegin(),contentApps_.cend(),[&](const auto& a){return a.id==entry.value;});
        // A registration this build cannot resolve is its own guard, with no OS error to report, so it
        // stays the plain titled page. A launch that fails after that has already raised startTracked's
        // error-code page carrying the OS's own reason; overwriting it here would throw that away.
        if(app==contentApps_.cend() || !QFileInfo(app->executable).isFile())
            showMessage(entry.title,assets_.text("explore_plugin_full","msg_error_game_start_failure",tr("An error occurred during the start operation.")),MessageKind::Page);
        else {
            QStringList launchArgs=app->arguments;
            const QString extraArgs=steamOverlay_.launchOptions.value(QStringLiteral("custom:")+app->id).trimmed();
            if(!extraArgs.isEmpty())launchArgs<<QProcess::splitCommand(extraArgs);
            if(app->kind==QLatin1String("game") && !gameRunning()) {
                auto copy=*app;
                copy.arguments=launchArgs;
                GameBoot::begin([this,copy,title=entry.title]{
                    coverLaunch(title,false,[this,copy,title]{return startTracked(copy.executable,copy.arguments,copy.workingDirectory,title,copy.display);});
                });
            } else startTracked(app->executable,launchArgs,app->workingDirectory,entry.title,app->display);
        }
        break;
    }
    case Action::OpenUrl:
        // A registered web app (row id custom:<id>) opens in a Chromium app/kiosk window on its own profile and is
        // tracked like a launched title (P6, audit/WEB-APPS.md). Everything else, and the fallback when no Chromium
        // browser is installed or the app says "window": "browser", is the OS default browser as before.
        if(launchWebApp(entry))break;
        if(kioskMode() && (entry.value.startsWith(QLatin1String("http://"),Qt::CaseInsensitive)
            || entry.value.startsWith(QLatin1String("https://"),Qt::CaseInsensitive))) {
            showMessage(entry.title,tr("Opening %1 in a web browser needs a keyboard and mouse, which this system does not use.").arg(entry.value),MessageKind::Page);
            break;
        }
        if(!QDesktopServices::openUrl(QUrl(entry.value)))showMessage(entry.title,assets_.text("explore_plugin_full","msg_error_game_start_failure",tr("An error occurred during the start operation.")),MessageKind::Page);
        break;
    case Action::RefreshContent:refreshContent();break;
    case Action::RefreshFriends:refreshDiscordFriends(true);break;
    // These two open a mouse-and-keyboard window the pad cannot operate or close: on the appliance (--kiosk) they would
    // trap the owner, so they say so instead and the pad keeps working. ROADMAP-1.0.md section 5.
    case Action::ImportApps:
        if(kioskMode()) {
            // No window the pad cannot drive: every manifest left in <data>/import is imported with the same validated
            // writer --import-apps uses, then renamed so it is not read twice. A PC drops the file there over the network.
            const QString title=QObject::tr("Import Games and Apps");
            QDir inbox(QDir(dataDirectory_).filePath(QStringLiteral("import")));
            inbox.mkpath(QStringLiteral("."));
            int imported=0;QStringList failed;
            for(const QString& name:inbox.entryList({QStringLiteral("*.json")},QDir::Files,QDir::Name)) {
                const QString path=inbox.filePath(name);QString error;
                if(ContentRegistry::importFile(path,QDir(dataDirectory_).filePath("apps.json"),error)){QFile::rename(path,path+QStringLiteral(".imported"));++imported;}
                else failed<<QStringLiteral("%1: %2").arg(name,error);
            }
            if(imported)refreshContent();
            if(!failed.isEmpty())showMessage(title,failed.join(QLatin1Char(0x0A)),MessageKind::Page);
            else if(imported)showMessage(title,QObject::tr("Imported %n manifest(s).","",imported),MessageKind::Page);
            else showMessage(title,QObject::tr("Nothing to import. Put a manifest (.json) in %1 and choose this again.").arg(QDir::toNativeSeparators(inbox.absolutePath())),MessageKind::Page);
        } else emit requestImportApps();
        break;
    case Action::ArtworkSettings:
        if(kioskMode())showMessage(QObject::tr("Artwork Settings"),QObject::tr("This needs a keyboard and mouse, which this system does not use. Artwork is fetched without it."),MessageKind::Page);
        else emit requestArtworkSettings();
        break;
    case Action::AddGame:case Action::AddGameChooseExe:case Action::AddGameField:
    case Action::AddGameChooseArtwork:case Action::AddGameSave:case Action::AddGameCancel:
        activateAddGame(entry);break;
    case Action::SpotifyApp:case Action::SpotifySignIn:case Action::SpotifySignOut:case Action::SpotifyNowPlaying:
    case Action::SpotifyLiked:case Action::SpotifyPlaylist:case Action::SpotifyTrack:case Action::SpotifyDevice:
        activateSpotify(entry);break;
    case Action::DlnaScan:case Action::DlnaServer:case Action::DlnaFolder:case Action::DlnaPhoto:
        activateDlna(entry);break;
    case Action::TailscaleApp:case Action::TailscaleToggle:case Action::TailscaleExitNodes:case Action::TailscaleExitNode:
    case Action::TailscalePeer:
        activateTailscale(entry);break;
    case Action::WolApp:case Action::WolWake:case Action::WolAddPage:case Action::WolAdd:
    case Action::HaApp:case Action::HaGroup:case Action::HaEntity:
        activateHome(entry);break;
    case Action::WeatherApp:case Action::WeatherUnits:activateWeather(entry);break;
    case Action::PsnSignIn:case Action::PsnPage:case Action::PsnLeaf:activatePsn(entry);break;
    case Action::PhoneRemote:activatePhoneRemote(entry);break;
    case Action::SystemUpdate:activateSystemUpdate(entry);break;
    case Action::ControllerDriver:activateControllerDriver(entry);break;
    case Action::GpuVsync:activateGpuVsync(entry);break;
    case Action::WifiApp:case Action::WifiConnect:activateWifi(entry);break;
    case Action::BluetoothApp:case Action::BluetoothPair:activateBluetooth(entry);break;
    case Action::Setup:activateSetup(entry);break;
    case Action::SystemCheck:openSystemCheck();break;
    case Action::JellyfinApp:openJellyfin(entry);break;
    case Action::Seerr:activateSeerr(entry);break;
    case Action::JellyfinSetup:case Action::JellyfinSetupField:case Action::JellyfinSetupCheck:case Action::JellyfinSetupSave:
    case Action::JellyfinSetupFind:case Action::JellyfinSetupPick:
        activateJellyfinSetup(entry);break;
    case Action::JellyfinFolder:
        if(entry.value.startsWith(QLatin1String("home:")))loadJellyfinHomePage(entry.value.mid(5),entry.title);
        else loadJellyfinPage(entry.value,entry.title);
        break;
    case Action::JellyfinPlay:openJellyfinMedia(entry);break;
    case Action::JellyfinMusicApp:openJellyfinMusic(entry);break;
    case Action::JellyfinMusicNode:openJellyfinMusicNode(entry);break;
    case Action::JellyfinMore:
        // A search page's More row carries the term in value and the page title in detail; a folder's
        // carries its parent id and the page title, exactly as before.
        if(!pages_.isEmpty() && !pages_.last().jellyfinMusic.isEmpty())loadJellyfinMusicPage(pages_.last().jellyfinMusic,pages_.last().jellyfinParent,pages_.last().jellyfinLibrary,entry.detail,entry.option.toInt());
        else if(!pages_.isEmpty() && pages_.last().jellyfinSearch)loadJellyfinSearchPage(entry.value,entry.detail,entry.option.toInt());
        else loadJellyfinPage(entry.value,entry.detail,entry.option.toInt());
        break;
    case Action::JellyfinSearch:
        // The keyboard belongs to the view: this asks for it through the one field-edit signal the
        // sign-in page already uses, with "search" as the field key, and the accepted text comes back
        // through setJellyfinSignInField("search", ...). No new view code.
        emit requestJellyfinFieldEdit(QStringLiteral("search"),QObject::tr("Search Jellyfin"),jellyfinSearchTerm_,false);
        break;
    case Action::JellyfinSignOut:signOutJellyfin();break;
    // The sign-in page's own rows. A field asks the view for the XMB keyboard on that field's current value,
    // masked for the password; Submit sends, Cancel leaves the page and aborts a request still running.
    case Action::JellyfinSignInField: {
        const QString field=entry.value;
        const QString initial=field=="server"?signInServer_:field=="username"?signInUser_:signInPassword_;
        emit requestJellyfinFieldEdit(field,entry.title,initial,field=="password");
        break;
    }
    case Action::JellyfinSignInRemember:
        // The explicit opt-in. Turning it off is effective immediately: the stored record is deleted
        // here, not on the next successful sign-in.
        signInRemember_=!signInRemember_;
        if(!signInRemember_)jellyfin_.forgetSession();
        qInfo().noquote()<<"jellyfin: stay signed in"<<(signInRemember_?"on":"off")
            <<(signInRemember_?"(an accepted sign-in will store the session for this Windows user)":"(the stored session record, if any, was deleted)");
        refreshJellyfinSignInPage();emit changed();
        break;
    case Action::JellyfinSignInSubmit:submitJellyfinSignIn();break;
    case Action::JellyfinSignInCancel:cancelJellyfinSignInPage();break;
    case Action::Unavailable:
        // hddHas*_ are only ever true when probeHddContent ran (never in a plain XMB_DUMP_ENTRIES run).
        if(entry.id==QLatin1String("trophy") && hddHasTrophies_){openTrophyCollection();break;}
        if(entry.id==QLatin1String("data") && hddHasGameData_){openGameDataUtility();break;}
        // A Continue Watching row whose file has gone says why, instead of the generic line, which would be
        // false: the feature exists, the file does not.
        showMessage(entry.title,(entry.id.startsWith("continue:") || entry.id.startsWith("savedata:") || entry.id==QLatin1String("start_at_signin") || entry.id.startsWith("setup:")
            || entry.id==QLatin1String("bddata") || entry.id==QLatin1String("video-editor")) && !entry.detail.isEmpty()
            ?entry.detail
            :unavailableReason(entry.id),MessageKind::Page);
        break;
    case Action::ResetPreferences:
        // The console's own chain for this row (SETTINGS 4.2: page_console_setting_init_top -> proceed ->
        // finish), with the strings that chain uses: msg_setting_init_ask1/ask2, msg_initializing and
        // msg_initialized/msg_error_init. It was a native-worded box before; the write itself is unchanged
        // (restoreDefaultSettings in settings_menu.cpp, one atomic multi-key call, app state only).
        beginResetWrite();
        break;
    case Action::SteamAccounts:openSteamAccounts();break;
    case Action::SteamCmd:activateSteamCmd(entry);break;
    case Action::SteamAccountSwitch:steamAccountSelected(entry.value);break;
    // A letter folder of a page the item menu's Group Content rebuilt: it opens that key's rows as an ordinary
    // page, so Circle returns to the letter list and the item menu's All puts the page back together.
    case Action::GroupFolder:openGroupFolder(entry);break;
    // P4: a user's Information page and its icon pages (openUserInfo and below).
    case Action::UserInfoIcon:openUserIcons(entry.value);break;
    case Action::UserInfoName: {
        QString name;
        for(const auto& profile:profiles_.profiles())if(profile.id==entry.value)name=profile.name;
        if(!name.isEmpty())emit requestRenameUser(entry.value,name);
        break;
    }
    case Action::UserIconChoice:
        if(!pages_.isEmpty())chooseUserIcon(pages_.last().userInfo,entry.value);
        break;
    case Action::UserIconFromFile:openUserIconFiles(entry.value);break;
    case Action::UserIconFile:
        if(!pages_.isEmpty())chooseUserIcon(pages_.last().userInfo,QStringLiteral("file"),entry.value);
        break;
    }
    emit changed();
}
// --- PS button -----------------------------------------------------------------------------------
// The console's behaviour, captured from RPCS3 on 2026-10-26 (audit/PS-BUTTON.md): a tap returns to the
// XMB and flashes the controller indicator; a hold opens a black system menu with Turn Off the System and
// Turn Off the Controller (and Quit Game while a title runs). A power action asks once before doing it.
void Shell::psTapped() {
    touch();
    if(psMenu_) { psMenuClose(); return; }
    // A PS tap pulls the user away from whatever surface was up, so a settings write waiting on its ask page
    // is abandoned rather than left half-asked: the value is not written and the store is untouched.
    if(settingsWrite_.stage==WriteStage::Ask)cancelSettingWrite(QStringLiteral("PS tap"));
    if(steamPrompt_)steamSwitchCancel(QStringLiteral("PS tap"));
    // Bring the XMB back over whatever the user was doing; the indicator itself is drawn by the view.
    clearMessage();status_.clear();
    emit psTapIndicator();
    emit changed();
}
void Shell::psHeld() {
    touch();
    if(psMenu_)return;
    psMenu_=true;psConfirmOff_=false;psSelection_=0;
    qInfo().noquote()<<"shell: PS menu opened";
    emit changed();
}
QStringList Shell::psMenuItems() const {
    QStringList items;
    if(titleRunning())items<<QObject::tr("Quit Game");
    items<<QObject::tr("Turn Off the System")<<assets_.text("impose_plugin","msg_power_off_controller",QObject::tr("Turn Off the Controller"));
    return items;
}
void Shell::psMenuMove(int delta) {
    touch();
    if(!psMenu_ || delta==0)return;
    if(psConfirmOff_){psSelection_=0;emit changed();return;}
    const int count=psMenuItems().size();
    psSelection_=(psSelection_+delta%count+count)%count;
    qInfo().noquote()<<"shell: PS menu selection"<<psSelection_;
    emit changed();
}
void Shell::psMenuActivate() {
    touch();
    if(!psMenu_)return;
    if(psConfirmOff_){ emit requestQuit(); return; }
    const auto items=psMenuItems();
    if(items.isEmpty())return;
    const QString item=items.value(std::clamp(psSelection_,0,int(items.size())-1));
    if(item==QObject::tr("Turn Off the System")) { psConfirmOff_=true; emit changed(); return; }
    if(item==QObject::tr("Quit Game")) {
        // Quit Game asks first (impose_plugin msg_game_quit_ask, TRACED string; the confirm step after the menu
        // row is INFERRED from it, audit/INGAME-XMB-DESIGN.md F12). The black menu closes and the box takes over.
        psMenu_=false;
        requestQuitGame();
        emit changed();
        return;
    }
    // The console powers the controller off itself; a Bluetooth/USB pad on a PC is owned by Windows, so
    // say so instead of pretending.
    showMessage(assets_.text("impose_plugin","msg_power_off_controller",QObject::tr("Turn Off the Controller")),QObject::tr("A controller connected to this PC is managed by Windows and stays on. Disconnect or power it off from the system."),MessageKind::Page);
    psMenu_=false;
    emit changed();
}
bool Shell::setDesktopControllerMouse(bool on) {
    if(!preferences_.setValue("desktop/controllerMouse",on))return false;
    emit changed();
    return true;
}
void Shell::setDesktopMode(bool on) {
    if(desktopMode_==on)return;
    desktopMode_=on;
    if(!on)touch();   // coming back is activity: Auto-Off restarts from now
}
QString Shell::pauseMediaForDesktop() {
    if(!mediaOpen_)return QStringLiteral("no media open");
    if(photoOpen()) {
        if(!slideshow_.isActive())return QStringLiteral("photo slideshow already paused");
        togglePlayback();return QStringLiteral("photo slideshow paused");
    }
    if(player_->playbackState()!=QMediaPlayer::PlayingState)return QStringLiteral("media already paused");
    if(videoOpen()){togglePlayback();return QStringLiteral("video paused (a hidden window has nothing to show)");}
    if(!keepMusicInDesktop()){togglePlayback();return QStringLiteral("music paused (desktop/keepMusic is off)");}
    return QStringLiteral("music keeps playing");
}
void Shell::psMenuClose() {
    touch();
    if(!psMenu_ && !psConfirmOff_)return;
    psMenu_=false;psConfirmOff_=false;
    emit changed();
}
// Circle backs out of the confirm step before closing the menu (FIDELITY-BEHAVIOUR P7). The console's own
// confirm legend reads "O cancels", so a Circle at "Turn Off the System?" returns to the two entries and a
// second Circle closes the menu. psMenuClose() stays the full close for a PS tap and Desktop Mode.
void Shell::psMenuBack() {
    touch();
    if(psConfirmOff_) {
        psConfirmOff_=false;
        qInfo().noquote()<<"shell: PS menu confirm cancelled; returning to the entries";
        emit changed();
        return;
    }
    psMenuClose();
}
// --- In-game XMB (plan F5, audit/INGAME-XMB-DESIGN.md) ---------------------------------------------------------
// The firmware's in-game XMB is the normal explore plugin with rows filtered by the `ingame` selector (TRACED,
// xmb_ingame.prx strings, category_*.xml). Seven columns carry the in-game-only `seg_gameexit` row (class
// xmlgameexit, label msg_game_quit2 "Quit Game", icon tex_quit); Users, Settings and Friends do not. The Game
// column also carries `seg_manual` (msg_soft_manual). Native policy limits these rows to the running content's
// column, rather than duplicating Quit Game across all seven. Where a row sits follows the XMBML root query
// order (F8, TRACED); this build's columns are shorter than the console's, so each position is the nearest
// native row after which the console's query falls (INFERRED).
quint32 Shell::runningTitlePid() const {
    if(adoptedPid_)return adoptedPid_;
    return (!game_.isNull() && game_->state()!=QProcess::NotRunning)?quint32(game_->processId()):0;
}
bool Shell::launcherOwnsPsTap() const {
    // input/psArbitration = "launcher" leaves the PS tap to RPCS3's Home Menu / Steam's Guide; the default ("xmb")
    // keeps the current behaviour. Game Settings > PS Button writes the key (owner decision D5).
    return preferences_.value("input/psArbitration").toString()==QLatin1String("launcher");
}
void Shell::syncInGameRows() {
    if(!titleRunning()){clearInGame();return;}
    for(int c=0;c<categories_.size();++c) {
        auto& category=categories_[c];
        // Native policy: one quit row, in the running content's column, not all seven firmware columns.
        if(category.id!=gameCategory_)continue;
        const bool present=std::any_of(category.entries.cbegin(),category.entries.cend(),[](const Entry& e){return e.id==QLatin1String("ingame:quit");});
        if(present)continue;
        const QString container=QStringLiteral("explore_category_")+category.id;
        QVector<Entry> add;
        Entry quit=item(QStringLiteral("ingame:quit"),assets_.text(container,"msg_game_quit2",QObject::tr("Quit Game")),
            QStringLiteral("tex_quit"),container,Action::QuitGame);
        quit.source=QStringLiteral("xmbml");   // category_*.xml #seg_gameexit
        add.push_back(std::move(quit));
        // ZF2: next to Quit Game. INFERRED: the firmware's in-game rows have no text entry; the icon is the firmware's keypad glyph.
        Entry text=item(QStringLiteral("ingame:text"),QObject::tr("Enter Text"),QStringLiteral("tex_notification_keypad"),QStringLiteral("system_plugin"),Action::EnterText);
        text.source=QStringLiteral("native");
        add.push_back(std::move(text));
        if(category.id==QLatin1String("game")) {
            Entry manual=item(QStringLiteral("ingame:manual"),assets_.text(container,"msg_soft_manual",QObject::tr("Software Manual")),
                QStringLiteral("tex_manual"),container,Action::GameManual);
            manual.source=QStringLiteral("xmbml");   // category_game.xml:397-409 #seg_manual
            add.push_back(std::move(manual));
        }
        const auto after=[&](const std::function<bool(const Entry&)>& match)->int {
            for(int i=0;i<category.entries.size();++i)if(match(category.entries[i]))return i+1;
            return -1;
        };
        int at=-1;
        const QString id=category.id;
        if(id==QLatin1String("game"))at=after([](const Entry& e){return e.id==QLatin1String("store");});            // after seg_welcome
        else if(id==QLatin1String("psn"))at=after([](const Entry& e){return e.id==QLatin1String("trophy");});       // after seg_trophy
        else if(id==QLatin1String("tv"))at=category.entries.isEmpty()?-1:1;                                         // after seg_welcome
        else if(id==QLatin1String("video"))at=after([](const Entry& e){return e.id==QLatin1String("video-editor");});
        else if(id==QLatin1String("music") || id==QLatin1String("photo"))at=after([](const Entry& e){return e.id==QLatin1String("playlists");});
        else if(id==QLatin1String("network")) {                                                                     // after seg_dlctrl
            at=after([](const Entry& e){return e.id==QLatin1String("seerr-downloads");});
            if(at<0)at=after([](const Entry& e){return e.action==Action::SteamDownloads;});
        }
        if(at<0) {   // fallback: before the first native row of this build, else last
            at=int(category.entries.size());
            for(int i=0;i<category.entries.size();++i)if(category.entries[i].source==QLatin1String("native")){at=i;break;}
        }
        at=std::clamp(at,0,int(category.entries.size()));
        for(int k=0;k<add.size();++k)category.entries.insert(at+k,add[k]);
        if(c<selections_.size() && at<=selections_[c])selections_[c]+=int(add.size());   // the focused row stays the focused row
        qInfo().noquote()<<QStringLiteral("ingame: row ingame:quit inserted in %1 at %2 (%3 rows)").arg(category.id).arg(at).arg(int(category.entries.size()));
    }
}
void Shell::clearInGame() {
    if(inGame_){psMenu_=false;psConfirmOff_=false;psSelection_=0;}
    inGame_=false;
    for(int c=0;c<categories_.size();++c) {
        auto& entries=categories_[c].entries;
        for(int i=int(entries.size())-1;i>=0;--i) {
            if(!entries[i].id.startsWith(QLatin1String("ingame:")))continue;
            entries.remove(i);
            if(c<selections_.size() && i<selections_[c])--selections_[c];
        }
        if(c<selections_.size())selections_[c]=std::clamp(selections_[c],0,std::max(0,int(entries.size())-1));
    }
}
void Shell::setInGame(bool on) {
    if(on && !titleRunning()){
        qInfo().noquote()<<QStringLiteral("ingame: entry ignored (no running title)");
        on=false;
    }
    if(inGame_==on)return;
    qInfo().noquote()<<"ingame: shell inGame="+QString::number(on?1:0)<<"title="+gameTitle_;
    if(on){inGame_=true;syncInGameRows();}
    else clearInGame();
    emit changed();
}
QString Shell::inGameHelpText() {
    // The resource string starts with the Circle gaiji (U+F892, TRACED in the dump); the view draws it like the
    // operation guide's Triangle (drawOptionHint).
    return assets_.text("xmb_ingame","msg_help_back_to_game",QString(QChar(0xF892))+QStringLiteral(": Back to Game Screen"));
}
void Shell::requestQuitGame() {
    if(!titleRunning()){qInfo().noquote()<<"ingame: Quit Game ignored (no title is running)";return;}
    const QString ask=assets_.text("impose_plugin","msg_game_quit_ask",QObject::tr("Do you want to quit the game?"));
    qInfo().noquote()<<"ingame: Quit Game asks:"<<ask<<"title="+gameTitle_;
    showConfirm(ask,QString(),[this]{quitRunningTitle();});
    emit changed();
}
// ZF2 (audit/ZF-TEXT-ENTRY.md): only while the in-game XMB is up over a tracked title. The view opens the OSK; nothing is sent until it
// confirms, and Circle sends nothing.
void Shell::requestEnterText() {
    if(!titleRunning() || !inGame_){qInfo().noquote()<<"ingame: Enter Text ignored (no in-game XMB over a running title)";return;}
    qInfo().noquote()<<"ingame: Enter Text opens the keyboard";
    emit requestTitleText();
}
// ZF1: the line carries no window title and no text; the full sentence is the log and the docs, the pop-up the short pair.
void Shell::notifyElevatedWindow() {
    qInfo().noquote()<<"elevation:"<<elevation::fullMessage();
    notify(elevation::noticeTitle(),elevation::noticeDetail(),QStringLiteral("tex_notification_caution"));
}
void Shell::quitRunningTitle() {
    // Only a title this XMB launched is ever closed, and only here, after the Yes answer.
    if(!gameRunning())return;
    quitTitle_=gameTitle_;quitStage_=1;
    if(!steamGameId_.isEmpty()) { quitSteamTitle();return; }
    if(adoptedPid_) {
        // An adopted browser is not our QProcess: the same three stages, on its process tree only.
        const quint32 pid=adoptedPid_;
        const int posted=postCloseToProcessTree(pid);
        bool ok=false;int grace=qEnvironmentVariableIntValue("XMB_QUIT_GRACE_MS",&ok);
        if(!ok || grace<0)grace=10000;
        qInfo().noquote()<<QStringLiteral("ingame: quit stage 1 WM_CLOSE posted to %1 window(s) of adopted pid %2, waiting up to %3 ms").arg(posted).arg(pid).arg(grace);
        QTimer::singleShot(grace,this,[this,pid]{
            if(adoptedPid_!=pid)return;
            quitStage_=2;
            qInfo().noquote()<<"ingame: quit stage 2 terminate (the title did not exit within the grace period)";
            postCloseToProcessTree(pid);
            QTimer::singleShot(3000,this,[this,pid]{
                if(adoptedPid_!=pid)return;
                quitStage_=3;
                qInfo().noquote()<<"ingame: quit stage 3 kill, tree of pid"<<pid<<"terminated:"<<webAdopt::terminateTree(pid);
            });
        });
        return;
    }
    if(game_.isNull() || game_->state()==QProcess::NotRunning)return;
    const quint32 pid=quint32(game_->processId());
    const int posted=postCloseToProcessTree(pid);
    bool ok=false;int grace=qEnvironmentVariableIntValue("XMB_QUIT_GRACE_MS",&ok);
    if(!ok || grace<0)grace=10000;
    qInfo().noquote()<<QStringLiteral("ingame: quit stage 1 WM_CLOSE posted to %1 window(s) of pid %2, waiting up to %3 ms").arg(posted).arg(pid).arg(grace);
    // Stages 2 and 3 are timers on the event loop, not a blocking wait, so the XMB keeps painting and a savedata
    // write the title is making is not cut short before the grace period ends. The guard re-checks the same process.
    const QPointer<QProcess> process=game_;
    QTimer::singleShot(grace,this,[this,process]{
        if(process.isNull() || process->state()==QProcess::NotRunning)return;
        quitStage_=2;
        qInfo().noquote()<<"ingame: quit stage 2 terminate (the title did not exit within the grace period)";
        process->terminate();
        QTimer::singleShot(3000,this,[this,process]{
            if(process.isNull() || process->state()==QProcess::NotRunning)return;
            quitStage_=3;
            qInfo().noquote()<<"ingame: quit stage 3 kill";
            process->kill();
        });
    });
}
bool Shell::steamFake() { return qEnvironmentVariable("XMB_STEAM_FAKE")==QLatin1String("1"); }
// Quit Game for a Steam title (audit/STEAM-QUIT.md). Steam's own "+app_stop" does not end a running game, so the game's own
// processes (image inside its install folder, plus their children) get the same three stages as any other title. steam.exe
// is not started on this path; Steam's registry flag clears by itself once they are gone and pollSteamGame returns the XMB.
void Shell::quitSteamTitle() {
    const QString appId=steamGameId_;
    if(steamQuitter_.active()){qInfo().noquote()<<"ingame: quit already in progress for"<<quitTitle_;return;}
    // A non-Steam shortcut has no install folder of its own to scope the stop to, and the XMB never closes processes
    // by a shared folder (an emulator folder holds many programs): the owner closes it from its own window.
    if(isSteamShortcutGameId(appId)) {
        qInfo().noquote()<<"ingame: quit not attempted for a non-Steam shortcut (no install folder to scope it to)";
        showMessage(quitTitle_,QObject::tr("This is a non-Steam shortcut. Close it from its own window or menu; the XMB does not stop it."),MessageKind::Page);
        return;
    }
    QString installDir;
    for(const auto& g:steamInstalled_.games)if(g.appId==appId){installDir=g.installDirectory;break;}
    if(installDir.isEmpty()) {
        const auto scan=scanSteam(steamRoot_);
        for(const auto& g:scan.games)if(g.appId==appId){installDir=g.installDirectory;break;}
    }
    bool ok=false;int grace=qEnvironmentVariableIntValue("XMB_QUIT_GRACE_MS",&ok);
    if(!ok || grace<0)grace=10000;
    const QString folder=QFileInfo(installDir).fileName();
    const auto state=steamAppState(appId);
    const QString observedRunning = state.status==SteamAppStatus::Unavailable
        ? QStringLiteral("unknown") : state.running ? QStringLiteral("1") : QStringLiteral("0");
    if(!installDir.isEmpty()) {
        const auto started=steamQuitter_.start(installDir,grace);
        if(started.processes>0) {
            qInfo().noquote()<<QStringLiteral("ingame: quit stage 1 WM_CLOSE posted to %1 window(s) of %2 process(es) [%3] in game folder \"%4\", waiting up to %5 ms (Steam registry running=%6)")
                .arg(started.windows).arg(started.processes).arg(started.names).arg(folder).arg(grace).arg(observedRunning);
            return;
        }
    }
    const QString reason=installDir.isEmpty()
        ?QObject::tr("The install folder of this title was not found in any Steam library.")
        :QObject::tr("No running process was found in the game folder \"%1\".").arg(folder);
    quitStage_=0;
    qWarning().noquote()<<"ingame: quit found no game process ("+reason+") ; falling back to steam +app_stop";
    QString stopError;
    if(steamStopApp(appId,steamRoot_,&stopError)) {
        qInfo().noquote()<<"shell: asked Steam to stop"<<appId<<"(fallback; no game process was found to close)";
        QTimer::singleShot(15000,this,[this,appId,reason,observationUnavailable=state.status==SteamAppStatus::Unavailable]{
            if(steamGameId_!=appId)return;
            qWarning().noquote()<<(observationUnavailable
                ? QStringLiteral("ingame: quit fallback: Steam status remained unavailable for %1 after 15 s").arg(appId)
                : QStringLiteral("ingame: quit fallback: Steam still reports %1 running after 15 s").arg(appId));
            quitStage_=0;
            const QString detail=observationUnavailable
                ? QObject::tr(" Steam was asked to stop the title, but Steam's status could not be confirmed. Close it from its own menu.")
                : QObject::tr(" Steam was asked to stop the title but it is still running. Close it from its own menu.");
            showMessage(quitTitle_,reason+detail,MessageKind::Page);
            emit changed();
        });
    } else {
        qWarning().noquote()<<"shell: Steam stop failed:"<<stopError;quitStage_=0;
        showMessage(quitTitle_,reason+QStringLiteral(" ")+stopError,MessageKind::Page);
    }
}
// --- Item options (Triangle) ----------------------------------------------------------------------
// The firmware's item menu is explore_plugin's `expage_menu`: rows are installed at run time from an array
// of table keys, Information is always the last row, the other rows appear only under the condition the
// builder checks, and there is no Close row at all - Circle dismisses the list (audit/ITEM-MENU-INFO-FIRMWARE
// A2-A4, A8). This build keeps that shape: every label below is read from explore_plugin_full's English
// text table (A3), and a firmware row whose condition this build cannot evaluate is left out rather than
// invented (the audit's appended phase 12.2 table names each one and the condition that is missing).
OptionLabel Shell::activateLabel(const Entry& entry) const {
    switch(entry.action) {
    case Action::Folder:case Action::SteamFolder:case Action::JellyfinFolder:case Action::JellyfinMusicApp:case Action::JellyfinMusicNode:
    case Action::Library:case Action::SteamStoreBrowse:case Action::SteamStoreSection:
    case Action::SteamDownloads:case Action::ReleaseGameJob:case Action::TrophySet:
        return {"msg_open","Open"};
    case Action::File:
        return categories_[category_].id=="photo"?OptionLabel{"msg_display","View"}:OptionLabel{"msg_play","Play"};
    case Action::JellyfinPlay:return entry.resumeMs>0?OptionLabel{"msg_resume","Resume"}:OptionLabel{"msg_play","Play"};
    case Action::Launch:case Action::LaunchSteam:case Action::LaunchApp:
        return {"msg_game_start","Start"};
    case Action::Information:return {"msg_display","View"};
    default:return {"msg_game_start","Start"};
    }
}
QString Shell::optionLabel(const OptionLabel& label) {
    // The table is the source. The fallback covers a flash image without explore_plugin_full.rco, the same
    // contract Assets::text already gives the shell's other firmware strings.
    if(!label.key || !*label.key)return label.fallback;
    return assets_.text("explore_plugin_full",QString::fromLatin1(label.key),label.fallback);
}
void Shell::addOption(const OptionLabel& label,OptionCommand command,const char* condition,bool enabled,
                      const QString& note,int index) {
    MenuOption row;
    row.title=optionLabel(label);
    row.command=command;
    row.index=index;
    row.enabled=enabled;
    row.note=note;
    row.labelKey=label.key?QString::fromLatin1(label.key):QString{};
    row.condition=QString::fromLatin1(condition);
    options_.push_back(row);
}
qint64 Shell::optionResumePoint(const Entry& entry) const {
    // The two resume stores this build keeps: the provider's own millisecond field for a Jellyfin row, and
    // media/resume for a local playable file (including a Continue Watching row, whose record is the reason
    // it is listed). A game title has neither, which is why Start never turns into Resume.
    if(entry.action==Action::JellyfinPlay)return entry.resumeMs;
    if(entry.action==Action::File && !entry.value.isEmpty())return resumePositionFor(entry.value);
    return 0;
}
bool Shell::optionIsLocalContent(const Entry& entry) const {
    // The firmware gates Copy on the item being copyable and Delete on local storage (A4); this build's
    // equivalent is a row backed by a path on this PC. A Continue Watching row is a resume record rather
    // than a library item, so the page's own remove command stands in for the file commands there.
    if(entry.id.startsWith("continue:"))return false;
    if(entry.action!=Action::File && entry.action!=Action::Folder)return false;
    if(entry.value.isEmpty() || QFileInfo(entry.value).isRelative())return false;
    return QFileInfo::exists(entry.value);
}
bool Shell::optionPageSortable() const {
    return !pages_.isEmpty() && !pages_.last().directory.isEmpty() && entries().size()>1;
}
// True on the row class the captured Game-column menu belongs to: a title that runs (installed, imported or
// Steam). The settled frame is that menu, and it is the only class whose full five-row shape is measured
// (frames/menu-options-open.png: Sort By / Group Content at ink 301-323 / 341-362, then Start / Delete /
// Information at 539-638), so only this class is rebuilt to it. The media and Continue Watching menus keep
// their measured row sets (F3/H2): no frame covers them with this item-menu source.
static bool isGameTitleRow(const Entry& entry) {
    return entry.action==Action::Launch || entry.action==Action::LaunchSteam || entry.action==Action::LaunchApp ||
           (entry.action==Action::InstallSteam && entry.id.startsWith(QLatin1String("steam:")));
}
// The firmware decides the guide per item class (explore_plugin: each class's hint getter returns
// msg_option_with_icon or 0; 63 getters call it). Which rows answer yes was measured on the RPCS3 rig, one
// grab 2 s after every focus arrival across all ten columns (FIDELITY-ROOT-BAR 6.1 update 3):
//   yes  the signed-in user row (Users); Corrupted Data (Game, a game-data content item)
//   no   every utility/application row: PlayStation Store, Saved Data Utility (PS3, minis/PSP), Memory Card
//        Utility, Internet Browser, Internet Search, What's New, Trophy Collection, PlayStation Plus, Video
//        Editor & Uploader, Search for Media Servers, Playlists, Photo Gallery, and the Settings rows.
// Here: any user row (the rig has one user, so other users are INFERRED to share its class) and a game title
// row (INFERRED: the game-content class family Corrupted Data belongs to; the rig has no installed title).
// Media files are not included: the rig has none, so their class is unmeasured.
bool Shell::focusedRowHasOptionHint() const {
    if(entries().isEmpty())return false;
    const auto& entry=entries()[std::clamp(selection(),0,int(entries().size())-1)];
    if(entry.disabled)return false;
    return entry.action==Action::SelectUser || isGameTitleRow(entry);
}
bool Shell::optionGroupable() const {
    // Group Content needs a list of titled rows and nothing else: this build groups by first letter, which every
    // ordinary list can do. A form (the sign-in page), a provider page (Steam store, Jellyfin, downloads) and a
    // Continue Watching page are not lists this build will reorder, so the row stays out there rather than
    // appearing over rows it cannot name. A page that is already grouped is still groupable (All / re-group).
    if(pages_.isEmpty() || entries().size()<2)return false;
    const auto& page=pages_.last();
    if(page.signIn || page.jfSetup || !page.steamCmd.isEmpty() || page.downloads || page.jellyfin || page.jellyfinViews || page.jellyfinSearch
       || page.steamAccounts || page.continuePage || page.userInfoStep)return false;
    for(const auto& entry:entries())if(entry.title.trimmed().isEmpty())return false;
    return true;
}
QString Shell::groupLetter(const QString& title) {
    // The group key of one row: its first letter, upper-cased; anything that is not a letter or a digit goes to
    // "#" so no row is lost and no group is invented. QString::toUpper() is used rather than a locale table so
    // the same title always lands in the same folder.
    const QString trimmed=title.trimmed();
    if(trimmed.isEmpty())return QStringLiteral("#");
    const QChar first=trimmed.at(0).toUpper();
    return first.isLetterOrNumber()?QString(first):QStringLiteral("#");
}
QString Shell::entryKind(const Entry& entry) const {
    // A Continue Watching row is always a remembered playable file, so the kind comes from the column it
    // is listed in rather than from the action (which is Unavailable on a stale row, and that is already
    // said in the row's own line and its Information page).
    if(entry.id=="continue")return QObject::tr("In progress");
    if(entry.id.startsWith("continue:"))return categories_[category_].id=="music"?QObject::tr("Music"):QObject::tr("Video");
    switch(entry.action) {
    case Action::Folder:case Action::Library:case Action::SteamFolder:case Action::JellyfinFolder:case Action::JellyfinMusicApp:case Action::JellyfinMusicNode:return assets_.text("explore_plugin_full","msg_folder",QObject::tr("Folder"));
    case Action::TrophySet:return QObject::tr("Trophy Set");
    case Action::File: {
        const auto& kind=categories_[category_].id;
        return kind=="photo"?assets_.text("explore_plugin_full","msg_image",QObject::tr("Image")):kind=="music"?QObject::tr("Music"):QObject::tr("Video");
    }
    case Action::Launch:case Action::LaunchApp:return assets_.text("explore_plugin_full","msg_game",QObject::tr("Game"));
    case Action::LaunchSteam:return QObject::tr("Steam game");
    case Action::SettingsPage:case Action::SettingChoices:return assets_.text("explore_plugin_full","msg_setting",QObject::tr("Settings"));
    case Action::Unavailable:return QObject::tr("Unavailable");
    case Action::SteamDownloads:return QObject::tr("Downloads");
    case Action::Information:return entry.id.startsWith("download:")?assets_.text("friendim_plugin","msg_download",QObject::tr("Download")):QObject::tr("Item");
    case Action::JellyfinApp:case Action::JellyfinPlay:return QObject::tr("Jellyfin media");
    case Action::JellyfinSearch:return assets_.text("newstore_plugin","msg_search_psn",QObject::tr("Search"));
    default:return QObject::tr("Item");
    }
}
void Shell::resetOptions() {
    optionsOpen_=optionsNested_=false;optionsSelection_=0;
    options_.clear();optionsParent_.clear();optionsTitle_.clear();
    playerPanel_=false;playFromBeginning_=false;
}
void Shell::buildOptions() {
    resetOptions();
    if(entries().isEmpty())return;
    const auto& entry=entries()[std::clamp(selection(),0,int(entries().size())-1)];
    if(!pages_.isEmpty() && pages_.last().downloads && entry.id.startsWith(QLatin1String("download:"))) {
        addOption({"",tr("Status")},OptionCommand::Information,"download-status");
        if(entry.action==Action::ReleaseGameJob)addReleaseDownloadOptions(entry);
        if(entry.id.startsWith(QLatin1String("download:seerr:")))addSeerrDownloadOptions(entry);
        // A Steam client row ("download:<appid>"): Resume for a paused title, Start for one only queued or waiting on
        // an update. A running download needs neither.
        {
            const QString appId=entry.id.mid(9);
            bool numeric=false;appId.toULongLong(&numeric);
            const auto state=steamDownloadStates_.constFind(appId);
            if(numeric && state!=steamDownloadStates_.cend()) {
                if(*state==QLatin1String("paused"))
                    addOption({"",assets_.text("explore_plugin_full","msg_download_restart",tr("Resume Download"))},OptionCommand::SteamDownloadResume,"steam-download");
                else if(*state==QLatin1String("queued") || *state==QLatin1String("update-pending") || *state==QLatin1String("idle"))
                    addOption({"",assets_.text("explore_plugin_full","msg_download_restart",tr("Resume Download"))},OptionCommand::SteamDownloadStart,"steam-download");
            }
        }
        if(hasPausableReleaseJobs() || hasSteamCmdJobsToToggle(true))
            addOption({"",tr("Pause All")},OptionCommand::ReleaseDownloadPauseAll,"download-job");
        if(hasPausedReleaseJobs() || hasSteamCmdJobsToToggle(false))
            addOption({"",tr("Resume All")},OptionCommand::ReleaseDownloadResumeAll,"download-job");
        return;
    }
    // ---- A PS3 saved-data row (save_data.cpp): the firmware's Copy / Delete / Information ------------------------
    // ps3_savedata_plugin's msg_copy / msg_del, here acting on the real save folder in dev_hdd0. Copy is a backup into
    // the app's data folder (the console copies to USB storage, which a PC has no fixed equivalent of); Delete goes to
    // the Recycle Bin, never unlinks, and is refused with FileOperations' own reason when the folder is not deletable.
    if(entry.id.startsWith(QLatin1String("savedata:ps3:dir:")) && !entry.localPath.isEmpty()) {
        addOption({"msg_copy","Copy"},OptionCommand::SaveDataCopy,"ps3-save",QFileInfo(entry.localPath).isDir(),
                  tr("Backs this saved data up to the savedata-backup folder in the XMB's data folder."));
        const QString refusal=saveDeleteRefusal(entry);
        addOption({"msg_del","Delete"},OptionCommand::SaveDataDelete,"ps3-save",refusal.isEmpty(),
                  refusal.isEmpty()?tr("Moves this saved data to the Recycle Bin."):refusal);
        addOption({"msg_info","Information"},OptionCommand::Information,"always-last");
        return;
    }
    // ---- A user row: explore_plugin's own table (FUN_0008cdf4, TRACED) ----------------------------------
    // With two or more users (user.num >= 2) the menu is table 0x27dc40: msg_logout, msg_auto_login (an On/Off
    // level, table 0x27dc50), msg_del, msg_info. With one user it is table 0x27dc58: msg_info alone.
    if(entry.action==Action::SelectUser) {
        if(userCount()>=2) {
            // P3. Log Out logs the signed-in user out whichever user row the menu was opened on (INFERRED: the
            // table carries no per-row condition); on the login column nobody is signed in, so it is listed
            // and cannot be chosen. Automatic Login opens its On/Off level (table 0x27dc50).
            addOption({"msg_logout","Log Out"},OptionCommand::UserLogOut,"user-row",!loggedOut_,
                      loggedOut_?tr("No user is logged in."):QString());
            addOption({"msg_auto_login","Automatic Login"},OptionCommand::UserAutoLogin,"user-row");
            options_.last().submenu=true;
            // Delete: the logged-in user's settings are in use, so this build refuses to delete that user
            // (Preferences::forgetProfile has the same rule). Whether the console offers the row for the
            // logged-in user is not traced.
            const bool active=entry.value==profiles_.activeId();
            addOption({"msg_del","Delete"},OptionCommand::UserDelete,"user-row",!active,
                      active?tr("Select another user before deleting this one."):QString());
        }
        addOption({"msg_info","Information"},OptionCommand::Information,"always-last");
        return;
    }
    // ---- A friend row (recording m2, 33-35 s): Status, Comment, Profile ----------------------------------------
    // Profile opens the friend's real profile page; Status and Comment are PlayStation Network features and are listed
    // with the reason they cannot act (friends_ui.h), never faked.
    if(entry.friendRow) {
        for(const auto& row:friendsui::friendOptions(!entry.profileUrl.isEmpty(),entry.presenceKnown)) {
            const auto command=row.kind==friendsui::OptionKind::Profile?OptionCommand::FriendProfile
                :row.kind==friendsui::OptionKind::Status?OptionCommand::FriendStatus:OptionCommand::FriendComment;
            addOption({"",row.title},command,"friend-row",row.enabled,row.note);
            options_.last().submenu=row.submenu;
        }
        return;
    }
    // ---- Spotify's Now Playing row: the commands Spotify takes for the active Connect device ---------------
    if(entry.action==Action::SpotifyNowPlaying) {
        addOption({"msg_play","Play"},OptionCommand::SpotifyResume,"spotify-now");
        addOption({"msg_pause","Pause"},OptionCommand::SpotifyPause,"spotify-now");
        addOption({"msg_next","Next"},OptionCommand::SpotifyNext,"spotify-now");
        addOption({"msg_prev","Previous"},OptionCommand::SpotifyPrevious,"spotify-now");
        return;
    }
    // ---- A Jellyfin album, artist or playlist row: start it from its row, in order or shuffled (audit/MUSIC-PLAN-2026-11-16.md) ----
    if(entry.action==Action::JellyfinMusicNode && jellyfin_.signedIn() &&
       (entry.setting==QLatin1String("album") || entry.setting==QLatin1String("artist") || entry.setting==QLatin1String("playlist"))) {
        const bool artist=entry.setting==QLatin1String("artist");
        addOption({"msg_play","Play"},OptionCommand::JellyfinPlayAll,"jellyfin-music",true,
                  artist?tr("Every song by this artist, album by album."):tr("Every track, in order."));
        addOption({"","Shuffle Play"},OptionCommand::JellyfinShuffleAll,"jellyfin-music",true,tr("Turns Shuffle on and starts at a random track."));
        addOption({"msg_open","Open"},OptionCommand::Activate,"jellyfin-music");
        if(entry.setting==QLatin1String("album"))   // an album can be flagged; an artist or a playlist is not offered it
            addOption({"",jfplayer::favoriteToggleLabel(entry.favorite)},OptionCommand::JellyfinToggleFavorite,"jellyfin-flag",true,
                      tr("Tells the Jellyfin server; the row changes once it has answered."));
        return;
    }
    // ---- A Spotify playlist row: start the whole playlist without opening it ---------------------------------
    if(entry.action==Action::SpotifyPlaylist) {
        addOption({"msg_play","Play"},OptionCommand::SpotifyPlayAll,"spotify-playlist");
        addOption({"","Shuffle Play"},OptionCommand::SpotifyShuffleAll,"spotify-playlist");
        addOption({"msg_open","Open"},OptionCommand::Activate,"spotify-playlist");
        return;
    }
    // ---- Playlists (playlist_plugin) ----------------------------------------------------------------------
    // A stored playlist row opens like a folder and can be deleted; the files it lists are never touched.
    if(entry.action==Action::Playlist) {
        addOption({"msg_open","Open"},OptionCommand::Activate,"playlist");
        // msg_edit: opens the two-pane editor (expage_select_list / expage_edit_list); explore_plugin's
        // msg_to_add_content_playlist_select_edit names it as where content is added.
        addOption({"msg_edit","Edit"},OptionCommand::PlaylistEdit,"playlist");
        addOption({"msg_del","Delete"},OptionCommand::PlaylistDelete,"playlist",true,
                  tr("Deletes this playlist. The files it lists stay on disk."));
        addOption({"msg_info","Information"},OptionCommand::Information,"always-last");
        return;
    }
    // ---- The Game-row class: the firmware's five rows, in its two groups -------------------------------
    // The settled 4.93 frame (frames/menu-options-open.png, re-measured this pass) is this menu: Sort By and
    // Group Content at ink 301-323 / 341-362 with a right-pointing chevron at x 1573..1583 on both and the
    // small purple square after Group Content at x 1517..1529 y 345..358, then a gap, then Start, Delete and
    // Information at 539-560 / 581-598 / 621-638. The previous build offered two rows here (Start,
    // Information), no utility group and no break (FIDELITY-SURFACES 6.3/6.4: 2 rows against 5).
    // Only this class is rebuilt: the media and Continue Watching menus keep their measured row sets.
    if(isGameTitleRow(entry)) {
        addOption({"msg_sort","Sort By"},OptionCommand::SortMenu,"game-row-list");
        options_.last().submenu=true;
        // Group Content opens the level the frame's own submenu shows (frames/menu-submenu-group-content.png:
        // By Format / By Album / All for that console's list). This build groups by first letter, so its level
        // offers By Title and All; the row still carries the frame's chevron and its gate badge.
        if(optionGroupable()) {
            addOption({"msg_folder_class","Group Content"},OptionCommand::GroupMenu,"game-row-list");
            options_.last().submenu=true;options_.last().gateBadge=true;
        }
        const int actionGroup=options_.size();
        addOption(entry.action==Action::InstallSteam?OptionLabel{"",assets_.text("explore_plugin_full","msg_install","Install")}:OptionLabel{"msg_game_start","Start"},OptionCommand::Activate,"game-title");
        // A Steam title: the Steam client's own pages and commands for it, as steam:// hand-offs (this build's
        // rows; the console has no Steam). Played time and the last session ride on the Library row's note.
        bool steamId=false;entry.value.toULongLong(&steamId);
        const bool steamRow=steamId && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam) &&
            !entry.id.startsWith(QLatin1String("steam-shortcut:"));   // a non-Steam shortcut has no store page, collections or SteamCMD jobs
        const bool steamInstalled=steamRow && entry.action==Action::LaunchSteam;
        if(steamRow || entry.id.startsWith(QLatin1String("custom:"))) {
            const QString overlayKey=steamRow?entry.value:entry.id;
            const bool isFav=steamOverlay_.favorites.contains(overlayKey);
            addOption({"",isFav?QStringLiteral("Remove from Favorites"):QStringLiteral("Add to Favorites")},
                      OptionCommand::SteamToggleFavorite,"steam-game",true,
                      isFav?tr("Removes this title from your Favorites collection."):tr("Adds this title to your Favorites collection."));
            addOption({"",QStringLiteral("Collections...")},OptionCommand::SteamCollectionMenu,"steam-game",true,
                      tr("Assign this title to a collection or create a new one."));
            options_.last().submenu=true;
            const QString currentArgs=steamOverlay_.launchOptions.value(overlayKey).trimmed();
            addOption({"",QStringLiteral("Launch Options...")},OptionCommand::SteamLaunchOptions,"steam-game",true,
                      currentArgs.isEmpty()?tr("Set custom command-line arguments for this title."):tr("Current: %1").arg(currentArgs));
            if(steamRow) {
                const auto mode=controllerOverride(overlayKey);
                addOption({"",tr("Controller Mode: %1").arg(mode==controller::Override::On?tr("On"):mode==controller::Override::Off?tr("Off"):tr("Default"))},
                          OptionCommand::SteamControllerMode,"steam-game",true,
                          tr("Whether this title gets a virtual Xbox 360 pad built from your controller. Default follows Game Settings."));
            }
        }
        if(steamRow) {
            const auto link=[&](const QString& title,int kind,const QString& note){
                addOption({"",title},OptionCommand::SteamLink,"steam-game");options_.last().index=kind;options_.last().note=note;
            };
            const QString played=steamActivityText(steamActivity_.value(entry.value),preferences_.value("clock/dateFormat").toInt());
            link(QStringLiteral("Open in Steam Library"),0,played.isEmpty()?tr("The game's page in the Steam client."):played);
            link(QStringLiteral("Store Page"),1,tr("The game's page on the Steam store."));
            if(steamInstalled) {
                link(QStringLiteral("Screenshots"),2,tr("This game's screenshots in Steam."));
                link(QStringLiteral("Verify Game Files"),3,tr("Steam checks the installed files and repairs them."));
            }
            // SteamCMD (audit/STEAMCMD.md): the XMB installs, updates and checks the game itself. Without SteamCMD the
            // one row is the way to set it up; the Steam-client hand-offs above stay as they are.
            if(steamCmdReady()) {
                const auto job=[&](const QString& title,int kind,const QString& note){
                    addOption({"",title},OptionCommand::SteamCmdJob,"steam-game");options_.last().index=kind;options_.last().note=note;
                };
                if(steamInstalled) {
                    job(QStringLiteral("Update with SteamCMD"),1,tr("SteamCMD brings the installed game up to date."));
                    job(QStringLiteral("Validate with SteamCMD"),2,tr("SteamCMD checks every file and repairs what differs."));
                } else {
                    job(QStringLiteral("Install with SteamCMD"),0,tr("SteamCMD downloads the game into your Steam library."));
                    if(steamcmd::steamLibraries(steamRoot_).size()>1) {
                        addOption({"",QStringLiteral("Choose Install Location...")},OptionCommand::SteamCmdChooseLibrary,"steam-game",true,
                                  tr("Pick which Steam library drive to install this game into."));
                        options_.last().submenu=true;
                    }
                    link(QStringLiteral("Install in Steam Client"),5,tr("Hands the install to the Steam window instead."));
                }
            } else if(!steamInstalled) {
                addOption({"",QStringLiteral("Set Up SteamCMD")},OptionCommand::SteamCmdSetup,"steam-game");
                options_.last().note=tr("Install games from here, without the Steam window.");
            }
        }
        // Delete is the firmware's always-present row (A4 row 4). An installed Steam title's files belong to the
        // Steam client, so Delete hands off to Steam's own uninstall (Steam confirms first). Any other title has
        // no delete backend here: an imported one's files belong to the emulator's install folder, so the row is
        // listed and cannot be chosen and its note says exactly that (the panel's disabled-row rule).
        if(steamInstalled) {
            addOption({"msg_del","Delete"},OptionCommand::SteamLink,"game-title",true,
                      tr("Steam uninstalls the game and asks to confirm first."));
            options_.last().index=4;
        } else
        addOption({"msg_del","Delete"},OptionCommand::Delete,"game-title",false,
                  tr("This native build does not delete a title's files; Steam and the emulator's install "
                     "folder own them."));
        addOption({"msg_info","Information"},OptionCommand::Information,"always-last");
        if(actionGroup>0 && actionGroup<int(options_.size()))options_[actionGroup].dividerBefore=true;
        return;
    }
    const qint64 resumeAt=entry.action==Action::Unavailable?0:optionResumePoint(entry);
    // Two groups, in the order the settled firmware frame shows them (ITEM-MENU-INFO-FIRMWARE G2: Sort By
    // and Group Content at ink 301-323 / 341-362, then Start, Delete, Information at 539-560 / 581-598 /
    // 621-638, with a gap between). Group 0 is the list-level/utility section and is built first, so
    // `actionGroup` below marks the first primary row; only that row carries `dividerBefore`, which is the
    // whole of the group data the view gets. No Display All row: nothing on these pages is grouped or
    // hidden. Group Content has no native store, so it stays out rather than being drawn inert (F3).
    if(optionPageSortable())
        addOption({"msg_sort","Sort By"},OptionCommand::SortMenu,"page-sortable");
    // Group 1 - the item's own actions. Its first row is the item's command (A4); the menu opens with focus
    // on it (the settled frame's bright row is Start), not on the utility row above.
    const int actionGroup=options_.size();
    // Its label comes from the row's kind (A3: Open for a folder/store row, Play for a playable file, View
    // for an image or an information row, Start for a game title) and becomes Resume while a resume record
    // exists.
    if(entry.action!=Action::Unavailable)
        addOption(resumeAt>0?OptionLabel{"msg_resume","Resume"}:activateLabel(entry),OptionCommand::Activate,
                  resumeAt>0?"resume-record":"actionable");
    // msg_play_begin. The firmware's restart row is what a resume record makes different from the title's own
    // command; without a record it would repeat row 0, so it is only offered when there is one.
    if(resumeAt>0)
        addOption({"msg_play_begin","Play from Beginning"},OptionCommand::PlayFromBeginning,"resume-record");
    // A Jellyfin video's streaming ceiling (this build's row; the console has no Jellyfin).
    if(entry.action==Action::JellyfinPlay && entry.mediaKind!=QLatin1String("Music")) {
        addOption({"","Streaming Quality"},OptionCommand::JellyfinQuality,"jellyfin-video");
        options_.last().note=jellyfinQualityText();
    }
    // The server's own watched and favourite flags: a video, and a series or season on a page of the library (never a library,
    // a home row or a music item). The row changes when the server has answered, not before.
    if(jellyfin_.signedIn() && !pages_.isEmpty() && pages_.last().jellyfin && !pages_.last().jellyfinViews && pages_.last().jellyfinMusic.isEmpty() &&
       !entry.id.startsWith(QLatin1String("jellyfin:home-")) && !entry.value.isEmpty() && entry.mediaKind!=QLatin1String("Music") &&
       (entry.action==Action::JellyfinPlay || entry.action==Action::JellyfinFolder)) {
        addOption({"",jfplayer::watchedToggleLabel(entry.played)},OptionCommand::JellyfinTogglePlayed,"jellyfin-flag",true,
                  tr("Tells the Jellyfin server; the row changes once it has answered."));
        addOption({"",jfplayer::favoriteToggleLabel(entry.favorite)},OptionCommand::JellyfinToggleFavorite,"jellyfin-flag",true,
                  tr("Tells the Jellyfin server; the row changes once it has answered."));
    }
    // A Jellyfin song: the favourite flag (a song has no watched flag; its play count is the server's).
    if(jellyfin_.signedIn() && entry.action==Action::JellyfinPlay && entry.mediaKind==QLatin1String("Music") && !entry.value.isEmpty() &&
       !pages_.isEmpty() && !pages_.last().jellyfinMusic.isEmpty())
        addOption({"",jfplayer::favoriteToggleLabel(entry.favorite)},OptionCommand::JellyfinToggleFavorite,"jellyfin-flag",true,
                  tr("Tells the Jellyfin server; the row changes once it has answered."));
    // A registered Jellyfin server's row: the address can be changed without editing apps.json (jellyfin_setup_shell.cpp).
    if(entry.action==Action::JellyfinApp)
        addOption({"","Change Server Address"},OptionCommand::JellyfinChangeAddress,"jellyfin-app",true,
                  tr("Opens the address page for this server. Signing in again is needed if the server changes."));
    // msg_copy / msg_del. The firmware's per-item file commands, offered only for local content (A4's Copy
    // condition). This build has no copy or delete backend, so both rows are listed and cannot be chosen:
    // the panel's disabled-row rule puts the reason on screen instead of pretending the command exists.
    // Inside a playlist, Delete takes the row out of the playlist (playlist_plugin's msg_help_move_delete_*
    // pairs Delete with the playlist editor), so the file commands give way to it there.
    const bool inPlaylist=!pages_.isEmpty() && !pages_.last().playlistId.isEmpty();
    if(inPlaylist && entry.id.startsWith(QLatin1String("playlistitem:"))) {
        // Move lives in the editor (Cross picks the row up in its playlist pane), so the item menu offers the
        // editor instead of a Move Up / Move Down pair.
        addOption({"msg_edit","Edit"},OptionCommand::PlaylistEdit,"playlist-item");
        addOption({"msg_del","Delete"},OptionCommand::PlaylistRemoveItem,"playlist-item",true,
                  tr("Removes this item from the playlist. The file stays on disk."));
    }
    // explore_plugin's msg_add_to_playlist, on a local music or photo file: the two kinds a Playlists folder
    // exists for (category_music.xml / category_photo.xml).
    const QString mediaKind=categories_[category_].id;
    if(!inPlaylist && entry.action==Action::File && optionIsLocalContent(entry) && (mediaKind=="music" || mediaKind=="photo")) {
        addOption({"msg_add_to_playlist","Add to Playlist"},OptionCommand::AddToPlaylist,"local-media");
        options_.last().submenu=true;
        int files=0;for(const auto& row:entries())if(row.action==Action::File && optionIsLocalContent(row))++files;
        if(files>1) {
            addOption({"",assets_.text("explore_plugin_full","msg_add_all_playlist","Add All")},OptionCommand::AddAllToPlaylist,"local-media");
            options_.last().title=assets_.text("playlist_plugin","msg_add_all_playlist","Add All");
            options_.last().note=tr("Adds the %1 files in this folder to a playlist.").arg(files);
            options_.last().submenu=true;
        }
    }
    if(!inPlaylist && optionIsLocalContent(entry)) {
        // Copy: to one of the chosen library folders, or this file's own folder (a numbered copy); never overwrites.
        addOption({"msg_copy","Copy"},OptionCommand::Copy,"local-content",entry.action==Action::File,
                  entry.action==Action::File?tr("Copies this file to a library folder."):tr("Only files can be copied here."));
        options_.last().submenu=true;
        // Delete moves the file to the Recycle Bin (file_ops.h), only inside the chosen library folders.
        const QString refusal=deleteRefusal(entry);
        addOption({"msg_del","Delete"},OptionCommand::Delete,"local-content",refusal.isEmpty(),
                  refusal.isEmpty()?tr("Moves this file to the Recycle Bin."):refusal);
        // Copy Multiple / Delete Multiple (msg_copy_plural / msg_del_plural): the firmware's marking mode
        // behind a select-all / deselect-all / decide row (BEHAVIOUR-GAPS 5, DIALOGS-FIRMWARE D6/D7). They
        // need a set to mark, so they appear only when the page lists more than one local file.
        int files=0;
        for(const auto& row:entries())if(row.action==Action::File && optionIsLocalContent(row))++files;
        if(files>1) {
            addOption({"msg_copy_plural","Copy Multiple"},OptionCommand::CopyPlural,"local-content");
            addOption({"msg_del_plural","Delete Multiple"},OptionCommand::DeletePlural,"local-content");
        }
    }
    if(entry.action==Action::SteamStoreSection || entry.id.startsWith(QLatin1String("store:"))) {
        addOption({"",QStringLiteral("Search Steam Store")},OptionCommand::SteamStoreSearch,"steam-store",true,
                  tr("Search Valve's storefront by title using the on-screen keyboard."));
    }
    if(inGame_ && titleRunning() && entry.id.startsWith(QLatin1String("ingame:")) && !qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        addOption({"",QStringLiteral("Save Screenshot")},OptionCommand::InGameScreenshot,"ingame-screenshot",true,
                  tr("Saves a screenshot of the running title to your Photo library."));
    }
    // The Continue Watching row is this build's own record, not a firmware item: the firmware has no row
    // for forgetting a resume point. Its label is the firmware's own generic remove word (`msg_eject` =
    // "Remove") rather than an English literal, and the note plus the confirm box say what is removed, so
    // the row cannot be read as deleting the file.
    if(entry.id.startsWith("continue:"))
        addOption({"msg_eject","Remove"},OptionCommand::RemoveResume,"continue-row",true,
                  tr("Removes this title from Continue Watching; the file stays on disk."));
    // Information is always the last row (A4's invariant; msg_info, the builder's own key at :60986).
    addOption({"msg_info","Information"},OptionCommand::Information,"always-last");
    // Mark the break only when there is a utility group to break from. With none, the list is one group and
    // the flag stays false, so the view draws the measured action rows unchanged.
    if(actionGroup>0 && actionGroup<int(options_.size()))options_[actionGroup].dividerBefore=true;
}
void Shell::logOptions(const Entry& entry) {
    QStringList titles,keys,conditions;
    for(const auto& option:options_) {
        titles<<option.title;
        keys<<(option.labelKey.isEmpty()?QStringLiteral("(native)"):option.labelKey);
        conditions<<option.condition;
    }
    // The established panel line (the harness and the audits read this shape), then the row provenance:
    // which RCO key each label came from and which condition put the row in this list.
    qInfo().noquote()<<"shell: options opened category="<<categories_[category_].id<<"depth="<<pages_.size()
        <<"entry="<<entry.id<<"rows="<<options_.size()<<titles.join('|');
    qInfo().noquote()<<"shell: options rows entry="<<entry.id<<"keys="<<keys.join('|')
        <<"conditions="<<conditions.join('|');
    // The group break the view draws from, as data: one line per group with the rows it holds. `break`
    // names the pair the gap sits between; `(none)` means the list is a single group.
    int groups=options_.isEmpty()?0:1,breakAt=-1;
    for(int i=0;i<options_.size();++i)if(options_[i].dividerBefore){++groups;breakAt=i;}
    qInfo().noquote()<<"shell: options groups entry="<<entry.id<<"groups="<<groups
        <<"break="<<(breakAt>0?options_[breakAt-1].title+QStringLiteral(" -> ")+options_[breakAt].title
                             :QStringLiteral("(none)"));
    // The two eject labels the audit corrected from "Eject Disc": msg_eject is now the Continue Watching
    // row's own label (the firmware's generic remove word), while msg_disc_eject still has no row because
    // this build has no optical drive. The check is that the table resolves the firmware's own words.
    qInfo().noquote()<<"shell: options eject labels msg_eject="<<optionLabel({"msg_eject","Remove"})
        <<"msg_disc_eject="<<optionLabel({"msg_disc_eject","Remove Disc"});
    // What each row asks the view to draw beside it (FIDELITY-SURFACES 6.5/6.6): a submenu chevron and the
    // gate badge. Empty on every row that carries neither, so a media-row menu prints an empty tail.
    {
        QStringList submenu,gate;
        for(int i=0;i<options_.size();++i) {
            if(options_[i].submenu)submenu<<options_[i].title;
            if(options_[i].gateBadge)gate<<options_[i].title;
        }
        qInfo().noquote()<<"shell: options flags entry="<<entry.id
            <<"submenu="<<(submenu.isEmpty()?QStringLiteral("(none)"):submenu.join('|'))
            <<"gateBadge="<<(gate.isEmpty()?QStringLiteral("(none)"):gate.join('|'));
    }
    if(!qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES"))return;
    // Every label the audit's map names (A3), resolved whether or not this build has a row for it: a key with
    // no row still proves what the firmware string says and keeps the omission checkable.
    static const OptionLabel probes[]={
        {"msg_open","Open"},{"msg_play","Play"},{"msg_display","View"},{"msg_game_start","Start"},
        {"msg_resume","Resume"},{"msg_play_begin","Play from Beginning"},{"msg_info","Information"},
        {"msg_sort","Sort By"},{"msg_display_all","Display All"},{"msg_folder_class","Group Content"},
        // The six sort pairs the firmware's table carries (A3). The two this build offers and the four
        // it cannot (no source) are all resolved here, so a dump shows the firmware's own label for each
        // and the missing sources are checkable rather than an assertion in a comment.
        {"msg_created_date_time_f","Creation Date"},{"msg_created_date_time_r","Creation Date"},
        {"msg_updated_date_f","Update Date"},{"msg_updated_date_r","Update Date"},
        {"msg_importeddate_f","Import Date"},{"msg_importeddate_r","Import Date"},
        {"msg_sale_year_f","Release Year"},{"msg_sale_year_r","Release Year"},
        {"msg_shootdate_f","Film Date"},{"msg_shootdate_r","Film Date"},
        {"msg_trophy_earned_f","Earned Date"},{"msg_trophy_earned_r","Earned Date"},
        {"msg_add_to_playlist","Add to Playlist"},{"msg_copy","Copy"},{"msg_copy_plural","Copy Multiple"},
        {"msg_del","Delete"},{"msg_del_plural","Delete Multiple"},{"msg_eject","Remove"},
        {"msg_disc_eject","Remove Disc"},{"msg_cancel","Cancel"},{"msg_cancel2","Cancel"},
        {"msg_check_for_update","Check for Update"},{"msg_game_update_history","Update History"},
        {"msg_internet_search","Internet Search"},{"msg_purchase","Purchase"},{"msg_about_game","About this Game"},
        {"msg_psmove_notice","PlayStation(R) Move Safety Notice"},
        {"msg_health_warning_psn","Health Warnings"},
        {"msg_intellectual_property_notices","Intellectual Property Notices"}};
    QJsonArray rows,labels,groupsJson;
    for(const auto& option:options_) {
        QJsonObject row{{"title",option.title},{"command",int(option.command)},{"enabled",option.enabled},
                        {"condition",option.condition},{"dividerBefore",option.dividerBefore},
                        {"submenu",option.submenu},{"gateBadge",option.gateBadge}};
        if(!option.labelKey.isEmpty())row.insert("key",option.labelKey);
        if(!option.note.isEmpty())row.insert("note",option.note);
        rows.push_back(row);
    }
    // The same groups the log line prints, with every row's title in build order: group 0 is the
    // list-level/utility section, group 1 the item actions, and any later group would carry dividerBefore.
    {
        QJsonArray current;
        int groupIndex=0;
        for(const auto& option:options_) {
            if(option.dividerBefore && !current.isEmpty()) {
                groupsJson.push_back(QJsonObject{{"group",groupIndex},{"dividerBefore",groupIndex>0},
                                                 {"rows",current}});
                current=QJsonArray();++groupIndex;
            }
            current.push_back(option.title);
        }
        if(!current.isEmpty())
            groupsJson.push_back(QJsonObject{{"group",groupIndex},{"dividerBefore",groupIndex>0},
                                             {"rows",current}});
    }
    for(const auto& probe:probes) {
        const QString text=optionLabel(probe);
        bool used=false;
        for(const auto& option:options_)if(option.labelKey==QString::fromLatin1(probe.key))used=true;
        labels.push_back(QJsonObject{{"key",QString::fromLatin1(probe.key)},{"text",text},{"row",used}});
    }
    QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".options.json");
    if(file.open(QIODevice::WriteOnly))
        file.write(QJsonDocument(QJsonObject{{"category",categories_[category_].id},{"depth",pages_.size()},
            {"entryId",entry.id},{"entryTitle",entry.title},{"rows",rows},{"groups",groupsJson},
            {"count",rows.size()},{"labels",labels}}).toJson());
}
void Shell::toggleOptions() {
    touch();
    if(optionsOpen_){dismissOptions();return;}
    if(!message_.isEmpty() || psMenu_ || busy())return;
    // The sign-in page is a form, not a content list: its five rows have no item-level options, and a panel
    // offering "Start"/"Information" over a password field is exactly the kind of noise a credential page
    // should not have. Triangle therefore does nothing there.
    if(!pages_.isEmpty() && (pages_.last().signIn || pages_.last().jfSetup || !pages_.last().steamCmd.isEmpty()))return;
    if(mediaOpen_) {
        // Triangle during video playback is the console's own control panel: subtitle, audio, repeat.
        // Anything else that reaches the player (music, a photo slideshow) keeps its old binding, so a
        // photo still rotates and a track still cycles Repeat.
        if(!videoOpen())return;
        playerPanelKind_=PlayerPanelKind::Extras;
        buildPlayerOptions();
        optionsOpen_=true;
        // Open on the current choice rather than on the first row: a stray Cross on an untouched panel
        // must not turn subtitles off when they are on.
        optionsSelection_=0;
        for(int i=0;i<options_.size();++i)if(options_[i].active){optionsSelection_=i;break;}
        interactionAudio_.play(InteractionAudio::Cue::Options);
        QStringList titles;for(const auto& option:options_)titles<<option.title;
        qInfo().noquote()<<"shell: playback panel opened rows="<<options_.size()<<"subtitles="<<subtitleTracks_.size()
            <<"audio="<<audioTracks_.size()<<titles.join('|');
        emit changed();
        return;
    }
    if(entries().isEmpty())return;
    // Multi-select marking: Triangle is the decide menu (Select All / Clear All / OK / Cancel), not the
    // item menu (BEHAVIOUR-GAPS 5). Cross on a row keeps marking it, so the item menu stays out of the way.
    if(multiSelect_) {
        buildMultiSelectOptions();
        optionsOpen_=true;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        qInfo().noquote()<<"shell: multi-select decide menu open kind="<<multiSelectKind_
            <<"marked="<<checkedIds_.size();
        emit changed();
        return;
    }
    // A settings choice column already is the options panel; Triangle there adds nothing.
    bool choiceColumn=true;
    for(const auto& e:entries())if(e.action!=Action::SetSetting){choiceColumn=false;break;}
    if(choiceColumn)return;
    buildOptions();
    if(options_.isEmpty())return;
    // The firmware opens the list with the item's own command focused (the settled frame's bright row is
    // Start), while the list-level rows sit above it. Start on the first action row when a utility group
    // exists, otherwise on row 0; Up from there reaches the utility group.
    optionsSelection_=0;
    for(int i=0;i<options_.size();++i)if(options_[i].dividerBefore){optionsSelection_=i;break;}
    optionsOpen_=true;
    interactionAudio_.play(InteractionAudio::Cue::Options);
    const auto& entry=entries()[std::clamp(selection(),0,int(entries().size())-1)];
    logOptions(entry);
    emit changed();
}
void Shell::optionsMove(int delta) {
    touch();
    if(!optionsOpen_ || options_.isEmpty() || delta==0)return;
    const int count=options_.size();
    // The item menu clamps at its ends: the firmware's Down x4 stops on Information and does not wrap or
    // scroll (audit/ITEM-MENU-INFO-FIRMWARE E1). The in-player panel is a different surface with no measured
    // traversal, so it keeps its existing wrap. A move that changes nothing is not a focus move and stays
    // silent, which is also why the boundary does not repeat the cursor cue.
    const int next=playerPanel_?(optionsSelection_+delta%count+count)%count
                                :std::clamp(optionsSelection_+delta,0,count-1);
    if(next==optionsSelection_)return;
    optionsSelection_=next;
    interactionAudio_.play(InteractionAudio::Cue::Move);
    qInfo().noquote()<<"shell: options selection"<<optionsSelection_<<options_[optionsSelection_].title;
    emit changed();
}
void Shell::optionsActivate() {
    touch();
    if(!optionsOpen_ || options_.isEmpty())return;
    const int index=std::clamp(optionsSelection_,0,int(options_.size())-1);
    const auto option=options_[index];
    // A row this build cannot honour says so instead of pretending: it stays listed (so the reason is
    // reachable) but Cross only reports it.
    if(!option.enabled) {
        interactionAudio_.play(InteractionAudio::Cue::Error);
        qInfo().noquote()<<"shell: option unavailable"<<option.title<<option.note;
        emit changed();
        return;
    }
    const auto entry=entries().value(std::clamp(selection(),0,std::max(0,int(entries().size())-1)));
    switch(option.command) {
    case OptionCommand::Activate:
        qInfo().noquote()<<"shell: options activate"<<option.title<<"entry="<<entry.id;
        resetOptions();
        activate(); // the entry's own action, exactly as Cross on the row
        break;
    case OptionCommand::Information:
        resetOptions();
        // A user row's Information is where the firmware edits the name (FUN_0008f42c builds a msg_user_name
        // field from user.info; FUN_0008f5ec checks and saves it). The same page is where user_plugin's icon
        // choice (msg_icon_image_select) is reached, so this build opens a page with the two fields: Icon opens
        // the icon page, User Name opens user_plugin's name page (P4, openUserInfo).
        if(entry.action==Action::SelectUser) {
            openUserInfo(entry.value);
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            emit changed();
            break;
        }
        showEntryInformation(entry);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    case OptionCommand::ReleaseDownloadPauseAll:
        resetOptions();
        pauseAllReleaseJobs();
        setSteamCmdJobsPaused(true);
        break;
    case OptionCommand::ReleaseDownloadResumeAll:
        resetOptions();
        resumeAllReleaseJobs();
        setSteamCmdJobsPaused(false);
        break;
    case OptionCommand::SeerrDownloadPause:
    case OptionCommand::SeerrDownloadResume:
    case OptionCommand::SeerrDownloadCancel:
    case OptionCommand::SeerrDownloadWatch:
        resetOptions();
        controlSeerrDownload(entry,option.command);
        emit changed();
        break;
    case OptionCommand::SteamDownloadStart:
    case OptionCommand::SteamDownloadResume: {
        const Entry row=entry;
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        startSteamClientDownload(row.id.mid(9),row.title,option.command==OptionCommand::SteamDownloadResume);
        emit changed();
        break;
    }
    case OptionCommand::ReleaseDownloadCancel:
    case OptionCommand::ReleaseDownloadRetry:
    case OptionCommand::ReleaseDownloadPause:
    case OptionCommand::ReleaseDownloadResume: {
        resetOptions();
        auto job=entry;
        switch(option.command) {
        case OptionCommand::ReleaseDownloadCancel:job.value=QStringLiteral("cancel");break;
        case OptionCommand::ReleaseDownloadRetry:job.value=QStringLiteral("retry");break;
        case OptionCommand::ReleaseDownloadPause:job.value=QStringLiteral("pause");break;
        case OptionCommand::ReleaseDownloadResume:job.value=QStringLiteral("resume");break;
        default:break;
        }
        activateReleaseJob(job);
        break;
    }
    case OptionCommand::SortMenu: {
        // The firmware's sort rows are six date pairs with the direction glyph in the string itself
        // (ITEM-MENU-INFO-FIRMWARE A3): msg_created_date_time_f/_r, msg_updated_date_f/_r,
        // msg_importeddate_f/_r, msg_sale_year_f/_r, msg_shootdate_f/_r, msg_trophy_earned_f/_r.
        // Only the two pairs this build has a per-row source for are offered: a local page row is a file
        // or folder, and QFileInfo gives its creation (birthTime, falling back to lastModified) and
        // modification time. The other four have no source at all (see the log line below and the audit's
        // D10 note): Import Date needs an import/first-seen record the scanner does not keep, Release Year
        // needs a per-row year nothing stores, Film Date needs an EXIF/container date parser that does not
        // exist in src/, and Earned Date needs trophy data (no PSN/trophy backend). A label that sorts
        // nothing would be worse than its absence, so they are not listed. There is no Close row: Circle
        // steps back to the item list.
        //
        // Nested level: the firmware's plane_menu1/2 are separate 128x272 plates (A2), while this build draws
        // the nested list in the same full-height band with the parent rows hidden; that is a recorded
        // mismatch (audit H4), not a plate rebuilt in this slice. The submenu's heading position is also
        // unmeasured - no frame shows an open level 1 (G4) - so it stays at the view's existing one-row-pitch
        // placement above the first baseline and is marked a fit in the audit (H3).
        int parentGroups=options_.isEmpty()?0:1;
        for(const auto& row:options_)if(row.dividerBefore)++parentGroups;
        optionsParent_=options_;optionsNested_=true;optionsTitle_=optionLabel({"msg_sort","Sort By"});
        options_.clear();
        addOption({"msg_created_date_time_f",QStringLiteral("Creation Date ")+QChar(0x25B2)},
                  OptionCommand::SortCreatedAscending,"sort-row");
        addOption({"msg_created_date_time_r",QStringLiteral("Creation Date ")+QChar(0x25BC)},
                  OptionCommand::SortCreatedDescending,"sort-row");
        addOption({"msg_updated_date_f",QStringLiteral("Update Date ")+QChar(0x25B2)},
                  OptionCommand::SortUpdatedAscending,"sort-row");
        addOption({"msg_updated_date_r",QStringLiteral("Update Date ")+QChar(0x25BC)},
                  OptionCommand::SortUpdatedDescending,"sort-row");
        // The Game-row class opens this level too (the frame's first utility row), and a title list has no file
        // to read a date from: the rows are then listed and cannot be chosen, with the reason on the row, rather
        // than offered as a sort that would reorder nothing. A local folder page keeps them enabled.
        {
            bool anyDate=false,anyGame=false;
            const auto& list=pages_.isEmpty()?categories_[category_].entries:pages_.last().entries;
            for(const auto& row:list) {
                if(row.id.startsWith(QLatin1String("steam:")) || row.id.startsWith(QLatin1String("custom:")))anyGame=true;
                if(row.value.isEmpty())continue;
                const QFileInfo info(row.value);
                if(info.exists() && (info.birthTime().isValid() || info.lastModified().isValid())){anyDate=true;break;}
            }
            if(anyGame && !qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
                addOption({"",QStringLiteral("Play Time ")+QChar(0x25BC)},OptionCommand::SortPlaytimeDescending,"sort-row",true,
                          tr("Sorts titles by total recorded Steam play time."));
                addOption({"",QStringLiteral("Size on Disk ")+QChar(0x25BC)},OptionCommand::SortSizeDescending,"sort-row",true,
                          tr("Sorts installed titles by size on disk."));
                addOption({"",QStringLiteral("Title (A-Z)")},OptionCommand::SortTitleAscending,"sort-row",true,
                          tr("Sorts titles alphabetically."));
            } else if(!anyDate && !anyGame)for(auto& row:options_) {
                row.enabled=false;
                row.note=tr("No row on this page carries a file date, so there is nothing for a date sort to order.");
            }
        }
        optionsSelection_=0;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        qInfo().noquote()<<"shell: options sort menu opened rows="<<options_.size()
            <<"labels=creation/update date pairs groups=1 parentGroups="<<parentGroups
            <<"heading=fit(unmeasured)"
            <<"enabled="<<(options_.isEmpty()?0:(options_.first().enabled?1:0))
            <<"unsupported=msg_importeddate_f/_r(no import record),msg_sale_year_f/_r(no per-row year),"
              "msg_shootdate_f/_r(no EXIF date),msg_trophy_earned_f/_r(no trophy data)";
        // The machine-readable half of the same record: the rows this build offers, and the four firmware
        // pairs it cannot, each with the missing source. Written beside the item-menu dump a scripted run
        // already asks for (XMB_DUMP_ENTRIES), so D10 is checkable without reading the log.
        if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
            QJsonArray rows;
            for(const auto& row:options_)rows.push_back(QJsonObject{{"title",row.title},
                {"key",row.labelKey},{"command",int(row.command)}});
            const QJsonArray unsupported{
                QJsonObject{{"keys","msg_importeddate_f/_r"},
                            {"reason","no import record: a page row is a file or folder and MediaEntry carries only path/title/size/modified, with no first-seen time"}},
                QJsonObject{{"keys","msg_sale_year_f/_r"},
                            {"reason","no per-row year: Entry and MediaEntry have no year field and no row source reads one"}},
                QJsonObject{{"keys","msg_shootdate_f/_r"},
                            {"reason","no EXIF or container date parser exists in src/"}},
                QJsonObject{{"keys","msg_trophy_earned_f/_r"},
                            {"reason","no trophy data: the PSN/trophy services are absent by decision"}}};
            QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".sort.json");
            if(file.open(QIODevice::WriteOnly))
                file.write(QJsonDocument(QJsonObject{{"page",pages_.isEmpty()?QString{}:pages_.last().title},
                    {"rows",rows},{"unsupported",unsupported}}).toJson());
        }
        emit changed();
        break;
    }
    case OptionCommand::SortCreatedAscending:
    case OptionCommand::SortCreatedDescending:
    case OptionCommand::SortUpdatedAscending:
    case OptionCommand::SortUpdatedDescending: {
        const bool created=option.command==OptionCommand::SortCreatedAscending||option.command==OptionCommand::SortCreatedDescending;
        const bool ascending=option.command==OptionCommand::SortCreatedAscending||option.command==OptionCommand::SortUpdatedAscending;
        resetOptions();
        bool anyFileDate=false;
        if(!pages_.isEmpty())for(const auto& row:pages_.last().entries) {
            if(!row.value.isEmpty() && QFileInfo(row.value).exists()){anyFileDate=true;break;}
        }
        if(anyFileDate)sortPageByDate(ascending,created);
        else sortGameEntries(created?(ascending?0:1):(ascending?2:3));
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    case OptionCommand::SortPlaytimeDescending:
    case OptionCommand::SortSizeDescending:
    case OptionCommand::SortTitleAscending: {
        const int mode=option.command==OptionCommand::SortPlaytimeDescending?4
                      :option.command==OptionCommand::SortSizeDescending?5:6;
        resetOptions();
        sortGameEntries(mode);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    // Group Content, the frame's second utility row (frames/menu-submenu-group-content.png shows the level it
    // opens: a list of `By ...` keys with All last, focused on the current choice). The level's own rows are
    // built by buildGroupContentMenu(); choosing one rebuilds the page, and Circle steps back to the item list
    // exactly like Sort By.
    case OptionCommand::GroupMenu: {
        buildGroupContentMenu();
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::GroupByTitle:
    case OptionCommand::GroupByCollection:
    case OptionCommand::GroupByStatus:
    case OptionCommand::GroupAll:
        resetOptions();
        groupPageBy(option.command);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    case OptionCommand::SteamToggleFavorite: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        resetOptions();
        if(!key.isEmpty()) {
            const bool removed=steamOverlay_.favorites.contains(key);
            if(removed)steamOverlay_.favorites.remove(key);
            else steamOverlay_.favorites.insert(key);
            saveSteamUserOverlay(dataDirectory_,steamOverlay_);
            applySteamOverlayAndRebuild();
            notify(entry.title,removed?tr("Removed from Favorites"):tr("Added to Favorites"),QStringLiteral("tex_notification_info"),false);
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
        }
        emit changed();
        break;
    }
    case OptionCommand::SteamCollectionMenu: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        optionsParent_=options_;optionsNested_=true;optionsTitle_=tr("Collections");
        options_.clear();
        QStringList names;
        for(const auto& c:collections_)if(!names.contains(c.name,Qt::CaseInsensitive))names.append(c.name);
        for(auto it=steamOverlay_.customCollections.cbegin();it!=steamOverlay_.customCollections.cend();++it)
            if(!names.contains(it.key(),Qt::CaseInsensitive))names.append(it.key());
        names.sort(Qt::CaseInsensitive);
        for(int i=0;i<names.size();++i) {
            const QString& colName=names[i];
            bool inCol=false;
            for(const auto& c:collections_)if(c.name.compare(colName,Qt::CaseInsensitive)==0 && c.appIds.contains(key)){inCol=true;break;}
            MenuOption row{colName,OptionCommand::SteamCollectionToggle};
            row.index=i;
            row.active=inCol;
            row.note=inCol?tr("In this collection (Cross removes a custom assignment)"):tr("Cross adds this title to %1").arg(colName);
            options_.push_back(row);
        }
        {
            MenuOption createRow{tr("New Collection..."),OptionCommand::SteamCollectionCreate};
            createRow.note=tr("Type a new collection name on the on-screen keyboard.");
            options_.push_back(createRow);
        }
        optionsSelection_=0;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::SteamCollectionToggle: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        const QString colName=option.title.trimmed();
        resetOptions();
        if(!key.isEmpty() && !colName.isEmpty()) {
            if(colName.compare(QStringLiteral("Favorites"),Qt::CaseInsensitive)==0) {
                if(steamOverlay_.favorites.contains(key))steamOverlay_.favorites.remove(key);
                else steamOverlay_.favorites.insert(key);
            } else {
                QStringList list=steamOverlay_.customCollections.value(colName);
                if(list.contains(key))list.removeAll(key);
                else list.append(key);
                steamOverlay_.customCollections.insert(colName,list);
            }
            saveSteamUserOverlay(dataDirectory_,steamOverlay_);
            applySteamOverlayAndRebuild();
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
        }
        emit changed();
        break;
    }
    case OptionCommand::SteamCollectionCreate: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        resetOptions();
        if(!key.isEmpty()) {
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            emit requestJellyfinFieldEdit(QStringLiteral("steam:new-collection:")+key,tr("New Collection Name"),{},false);
        }
        emit changed();
        break;
    }
    case OptionCommand::SteamControllerMode: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        resetOptions();
        if(!key.isEmpty()) {
            // Default -> On -> Off -> Default.
            const auto current=controllerOverride(key);
            const auto next=current==controller::Override::Default?controller::Override::On:current==controller::Override::On?controller::Override::Off:controller::Override::Default;
            if(next==controller::Override::Default)steamOverlay_.controllerMode.remove(key);
            else steamOverlay_.controllerMode.insert(key,controller::overrideName(next));
            saveSteamUserOverlay(dataDirectory_,steamOverlay_);
            notify(tr("Controller Mode"),next==controller::Override::On?tr("On for this title"):next==controller::Override::Off?tr("Off for this title"):tr("Default for this title"),QStringLiteral("tex_notification_info"),false);
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
        }
        emit changed();
        break;
    }
    case OptionCommand::SteamLaunchOptions: {
        bool numeric=false;entry.value.toULongLong(&numeric);
        const QString key=(numeric && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))?entry.value:entry.id;
        resetOptions();
        if(!key.isEmpty()) {
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            emit requestJellyfinFieldEdit(QStringLiteral("steam:launch-options:")+key,
                tr("Launch Options (%1)").arg(entry.title),
                steamOverlay_.launchOptions.value(key),false);
        }
        emit changed();
        break;
    }
    case OptionCommand::SteamStoreSearch:
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit requestJellyfinFieldEdit(QStringLiteral("steamstore:search"),tr("Search Steam Store"),steamStoreSearchTerm_,false);
        emit changed();
        break;
    case OptionCommand::InGameScreenshot:
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit requestInGameScreenshot();
        emit changed();
        break;
    case OptionCommand::SteamCmdChooseLibrary: {
        const QStringList libraries=steamcmd::steamLibraries(steamRoot_);
        const QString stored=preferences_.value("steamcmd/library").toString();
        optionsParent_=options_;optionsNested_=true;optionsTitle_=tr("Choose Install Location");
        options_.clear();
        for(int i=0;i<libraries.size();++i) {
            const QString& lib=libraries[i];
            MenuOption row{QDir::toNativeSeparators(lib),OptionCommand::SteamCmdChooseLibraryTarget};
            row.index=i;
            row.active=(lib.compare(stored,Qt::CaseInsensitive)==0) || (stored.isEmpty() && i==0);
            const QStorageInfo storage(lib);
            if(storage.isValid() && storage.bytesAvailable()>0)
                row.note=tr("%1 free").arg(downloadSize(storage.bytesAvailable()));
            else row.note=tr("Install %1 into this Steam library.").arg(entry.title);
            if(row.active)optionsSelection_=i;
            options_.push_back(row);
        }
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::SteamCmdChooseLibraryTarget: {
        const QStringList libraries=steamcmd::steamLibraries(steamRoot_);
        const QString chosenLib=libraries.value(option.index);
        const Entry row=entry;
        resetOptions();
        if(!chosenLib.isEmpty()) {
            preferences_.setValue("steamcmd/library",chosenLib);
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            steamCmdStartJob(row.value,row.title,0,chosenLib);
        }
        break;
    }
    // Forget this row's remembered position and rebuild the page it was listed on. Removing is a
    // destructive change to this build's own state, so it asks first with the firmware's two-button box:
    // buttons msg_ok/msg_cancel on Cross/Circle, snd_decide only when Cross accepts (TRACED 0x00341870).
    // The body is this build's wording - no firmware string covers removing a resume point.
    case OptionCommand::SpotifyPause:case OptionCommand::SpotifyResume:
    case OptionCommand::SpotifyNext:case OptionCommand::SpotifyPrevious:
        resetOptions();
        spotifyCommand(option.command);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    case OptionCommand::SteamCmdJob: {
        const Entry row=entry;const int kind=option.index;
        resetOptions();
        if(titleRunning()) {
            interactionAudio_.play(InteractionAudio::Cue::Error);
            showMessage(row.title,QObject::tr("Quit the running game before running SteamCMD."),MessageKind::Page);
            emit changed();
            break;
        }
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        if(steamhide::readClientState(steamRegistryKeyPath()).signedIn()) {
            showConfirm(row.title,
                QObject::tr("Steam is currently signed in on this PC. Running SteamCMD signs the Steam client out.\n\nContinue with SteamCMD anyway?"),
                [this,appId=row.value,title=row.title,kind]{steamCmdStartJob(appId,title,kind);});
            emit changed();
            break;
        }
        steamCmdStartJob(row.value,row.title,kind);
        break;
    }
    case OptionCommand::SteamCmdSetup:
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        openSteamCmdPage();
        emit changed();
        break;
    case OptionCommand::FriendProfile:
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        if(kioskMode() && !entry.profileUrl.isEmpty()) {
            showMessage(entry.title,QObject::tr("Opening %1 in a web browser needs a keyboard and mouse, which this system does not use.").arg(entry.profileUrl),MessageKind::Page);
        } else if(!entry.profileUrl.isEmpty() && !QDesktopServices::openUrl(QUrl(entry.profileUrl)))
            showMessage(entry.title,QObject::tr("The profile page could not be opened."),MessageKind::Page);
        emit changed();
        break;
    case OptionCommand::FriendStatus:
    case OptionCommand::FriendComment:
        // Only reachable when the row is enabled (a real presence value); the panel closes on the friend's own status.
        resetOptions();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        showMessage(entry.title,entry.statusText.isEmpty()?(entry.presenceState?QObject::tr("Online"):QObject::tr("Offline")):entry.statusText,MessageKind::Page);
        emit changed();
        break;
    case OptionCommand::SteamLink: {
        static const char* const routes[]={"steam://nav/games/details/%1","steam://store/%1","steam://open/screenshots/%1",
                                           "steam://validate/%1","steam://uninstall/%1","steam://install/%1"};
        resetOptions();
        bool numeric=false;entry.value.toULongLong(&numeric);
        if(!numeric || option.index<0 || option.index>5)break;
        const QString steamExe=steamRoot_.isEmpty()?QString{}:QDir(steamRoot_).filePath(QStringLiteral("steam.exe"));
        const bool haveClientExe=qEnvironmentVariable("XMB_STEAM_INSTALL_URL")!=QLatin1String("1")
            && !steamExe.isEmpty() && QFileInfo(steamExe).isFile();
        if(option.index==3 || option.index==4) {
            if(titleRunning()) {
                interactionAudio_.play(InteractionAudio::Cue::Error);
                showMessage(entry.title,
                    option.index==3?QObject::tr("Quit the running game before verifying files.")
                                   :QObject::tr("Quit the running game before uninstalling."),
                    MessageKind::Page);
                emit changed();
                break;
            }
            if(haveClientExe) {
                interactionAudio_.play(InteractionAudio::Cue::Confirm);
                if(option.index==3) {
                    runSteamClientAction(QStringLiteral("+app_start_validation"),entry.value,entry.title,
                        QObject::tr("Asked Steam to verify %1.").arg(entry.title),0);
                } else {
                    showConfirm(entry.title,
                        QObject::tr("Uninstall %1?\n\nThis removes the game's installed files from your Steam library.").arg(entry.title),
                        [this,appId=entry.value,title=entry.title]{
                            runSteamClientAction(QStringLiteral("+app_uninstall"),appId,title,
                                QObject::tr("Asked Steam to uninstall %1.").arg(title),10000);
                        });
                }
                emit changed();
                break;
            }
        }
        if(option.index==5 && haveClientExe) {
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            startSteamClientDownload(entry.value,entry.title,false);
            emit changed();
            break;
        }
        const QUrl url(QString::fromLatin1(routes[option.index]).arg(entry.value));
        qInfo().noquote()<<"steam: hand-off"<<url.toString()<<"for"<<entry.title;
        if(QDesktopServices::openUrl(url))interactionAudio_.play(InteractionAudio::Cue::Confirm);
        else showMessage(entry.title,tr("Steam could not be opened."),MessageKind::Page);
        emit changed();
        break;
    }
    case OptionCommand::JellyfinChangeAddress: {
        const QString appId=entry.value;
        resetOptions();
        openJellyfinSetupPage(appId);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    case OptionCommand::JellyfinQuality:openJellyfinQualityList();break;
    case OptionCommand::JellyfinTogglePlayed:case OptionCommand::JellyfinToggleFavorite: {
        const Entry row=entry;
        resetOptions();
        toggleJellyfinFlag(row,option.command==OptionCommand::JellyfinToggleFavorite);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    case OptionCommand::JellyfinPlayAll:case OptionCommand::JellyfinShuffleAll: {
        const Entry row=entry;
        resetOptions();
        startJellyfinPlayAll(row,option.command==OptionCommand::JellyfinShuffleAll);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    case OptionCommand::PlayerSpeed:openSpeedList();break;
    case OptionCommand::PlayerSpeedTarget:chooseSpeed(option.index);break;
    case OptionCommand::ToggleAutoplayNext:
        preferences_.setValue("jellyfin/autoplayNext",!autoplayNextEnabled());
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        refreshPlayerOptions();
        break;
    case OptionCommand::JellyfinQualityTarget:chooseJellyfinQuality(option.index);break;
    case OptionCommand::JellyfinAudioStream:chooseJellyfinAudio(option.index);notePlayerInfo("tex_i_sound",option.title);break;
    case OptionCommand::PlayerChapters:openChapterList();break;
    case OptionCommand::PlayerChapterTarget:chooseChapter(option.index);break;
    case OptionCommand::SpotifyPlayAll:case OptionCommand::SpotifyShuffleAll: {
        const Entry row=entry;
        resetOptions();
        startSpotifyPlaylist(row,option.command==OptionCommand::SpotifyShuffleAll);
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    }
    // Add to Playlist: the level lists this user's playlists of the column's kind under playlist_plugin's
    // "Select a playlist." (msg_select_playlist). With none, its one row says to create one first.
    case OptionCommand::AddToPlaylist: {
        const QString type=categories_[category_].id;
        optionsParent_=options_;optionsNested_=true;
        optionsTitle_=assets_.text("playlist_plugin","msg_select_playlist","Select a playlist.");
        options_.clear();
        const auto lists=playlists_.list(type);
        for(int i=0;i<lists.size();++i) {
            MenuOption row{lists[i].name,OptionCommand::AddToPlaylistTarget};
            row.index=i;
            row.note=playlistCountText(type,int(lists[i].items.size()));
            options_.push_back(row);
        }
        if(lists.isEmpty()) {
            MenuOption row{assets_.text("playlist_plugin","msg_create_new_playlist","Create New Playlist"),OptionCommand::AddToPlaylistTarget};
            row.enabled=false;row.note=tr("There is no playlist yet. Create one in the Playlists folder first.");
            options_.push_back(row);
        }
        optionsSelection_=0;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::AddToPlaylistTarget: {
        const auto lists=playlists_.list(categories_[category_].id);
        if(option.index<0 || option.index>=lists.size())break;
        const auto target=lists[option.index];
        resetOptions();
        const auto result=playlists_.add(target.id,entry.value);
        if(result==PlaylistStore::Result::Ok) {
            qInfo().noquote()<<"playlists: added"<<QFileInfo(entry.value).fileName()<<"to"<<target.name;
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            refreshPlaylistPages();
        } else showPlaylistResult(result);
        emit changed();
        break;
    }
    case OptionCommand::PlaylistDelete: {
        resetOptions();
        const QString id=entry.value,name=entry.title;
        showConfirm(assets_.text("explore_plugin_full","msg_delete_playlist_ask",tr("The playlist will be deleted.")+QLatin1Char(0x0A)+tr("Are you sure you want to continue?")),QString(),
            [this,id,name]{
                const auto result=playlists_.remove(id);
                if(result==PlaylistStore::Result::Ok){qInfo().noquote()<<"playlists: deleted"<<name;refreshPlaylistPages();}
                else showPlaylistResult(result);
                emit changed();
            });
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::PlaylistEdit: {
        resetOptions();
        const QString id=entry.action==Action::Playlist?entry.value:(pages_.isEmpty()?QString{}:pages_.last().playlistId);
        const auto* playlist=playlists_.find(id);
        if(!playlist)break;
        // explore_plugin refuses the editor when there is nothing of that kind to pick from.
        if(playlistLibraryFiles(playlist->type).isEmpty()) {
            interactionAudio_.play(InteractionAudio::Cue::Error);
            showMessage(playlist->type=="photo"
                ?assets_.text("explore_plugin_full","msg_error_cannot_edit_playlist_no_image","There are no images on the system storage. The playlist cannot be edited.")
                :assets_.text("explore_plugin_full","msg_error_cannot_edit_playlist_no_track","There are no tracks on the system storage. The playlist cannot be edited."),MessageKind::Inline);
        } else {
            qInfo().noquote()<<"playlists: editor opened for"<<playlist->name;
            interactionAudio_.play(InteractionAudio::Cue::Options);
            emit requestPlaylistEdit(id);
        }
        emit changed();
        break;
    }
    case OptionCommand::AddAllToPlaylist: {
        const QString type=categories_[category_].id;
        optionsParent_=options_;optionsNested_=true;
        optionsTitle_=assets_.text("playlist_plugin","msg_select_playlist","Select a playlist.");
        options_.clear();
        const auto lists=playlists_.list(type);
        for(int i=0;i<lists.size();++i) {
            MenuOption row{lists[i].name,OptionCommand::AddAllToPlaylistTarget};
            row.index=i;row.note=playlistCountText(type,int(lists[i].items.size()));
            options_.push_back(row);
        }
        if(lists.isEmpty()) {
            MenuOption row{assets_.text("playlist_plugin","msg_create_new_playlist","Create New Playlist"),OptionCommand::AddAllToPlaylistTarget};
            row.enabled=false;row.note=tr("There is no playlist yet. Create one in the Playlists folder first.");
            options_.push_back(row);
        }
        optionsSelection_=0;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::AddAllToPlaylistTarget: {
        const auto lists=playlists_.list(categories_[category_].id);
        if(option.index<0 || option.index>=lists.size())break;
        const auto target=lists[option.index];
        QStringList paths;
        for(const auto& row:entries())if(row.action==Action::File && optionIsLocalContent(row))paths<<row.value;
        resetOptions();
        int added=0;
        const auto result=playlists_.addAll(target.id,paths,&added);
        if(result==PlaylistStore::Result::Ok) {
            qInfo().noquote()<<"playlists: added"<<added<<"of"<<paths.size()<<"file(s) to"<<target.name;
            notify(target.name,tr("Added %1 of %2 files.").arg(added).arg(paths.size()));
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            refreshPlaylistPages();
        } else showPlaylistResult(result);
        emit changed();
        break;
    }
    case OptionCommand::PlaylistRemoveItem: {
        resetOptions();
        const QString id=pages_.isEmpty()?QString{}:pages_.last().playlistId;
        const int itemIndex=entry.id.mid(QStringLiteral("playlistitem:").size()).toInt();
        const auto result=playlists_.removeItem(id,itemIndex);
        if(result==PlaylistStore::Result::Ok) {
            qInfo().noquote()<<"playlists: removed item"<<itemIndex<<"from"<<id;
            interactionAudio_.play(InteractionAudio::Cue::Confirm);
            refreshPlaylistPages();
        } else showPlaylistResult(result);
        emit changed();
        break;
    }
    case OptionCommand::RemoveResume: {
        resetOptions();
        const auto id=entry.id,title=entry.title;
        showConfirm(QObject::tr("Continue Watching"),
            QObject::tr("Do you want to remove this title from Continue Watching?"),
            [this,id,title]{removeContinueEntry(id.mid(QStringLiteral("continue:").size()),title);});
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::PlayFromBeginning:
        // msg_play_begin, the firmware's restart row. A Jellyfin item restarts through its own re-open with
        // the resume bypass; a local file sets the one-shot flag startQueuedMedia reads below.
        resetOptions();
        if(entry.action==Action::JellyfinPlay)openJellyfinMedia(entry,true);
        else if(entry.action==Action::File) {playFromBeginning_=true;openFile(entry);}
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        emit changed();
        break;
    // Delete a user: explore_plugin FUN_0008f9b4 cases 4, 5 and 8 (TRACED) - a Yes/No box with
    // msg_user_del_ask, then a second Yes/No box with msg_user_del_2nd_ask, then msg_wait while it runs.
    // Both boxes start on No (showConfirm), and No on either leaves the user untouched.
    case OptionCommand::UserDelete: {
        resetOptions();
        const QString id=entry.value;
        showConfirm(assets_.text("explore_plugin_full","msg_user_del_ask",
                        "If you delete the User, saved data for PlayStation®3 format software, messages, trophies "
                        "and other information will also be deleted.\nAre you sure you want to continue?"),QString(),
            [this,id]{
                showConfirm(assets_.text("explore_plugin_full","msg_user_del_2nd_ask",
                                assets_.text("explore_plugin_full","msg_user_del_2nd_ask","Are you sure you want to delete the user?")),QString(),
                    [this,id]{
                        showMessage(assets_.text("explore_plugin_full","msg_wait","Please wait..."),MessageKind::Box);
                        emit changed();
                        QTimer::singleShot(0,this,[this,id]{clearMessage();deleteUser(id);emit changed();});
                    });
                emit changed();
            });
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::UserLogOut: {
        // msg_logout_ask, then the login column (P3).
        resetOptions();
        if(loggedOut_)break;
        showConfirm(assets_.text("explore_plugin_full","msg_logout_ask","Do you want to log out?"),QString(),
                    [this]{logOut();});
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::UserAutoLogin: {
        // The On/Off level (table 0x27dc50). The current value is the focused one and carries `active`.
        const bool on=profiles_.autoLoginId()==entry.value && !entry.value.isEmpty();
        optionsParent_=options_;optionsNested_=true;optionsTitle_=optionLabel({"msg_auto_login","Automatic Login"});
        options_.clear();
        addOption({"msg_on","On"},OptionCommand::UserAutoLoginTarget,"auto-login",true,QString(),1);
        addOption({"msg_off","Off"},OptionCommand::UserAutoLoginTarget,"auto-login",true,QString(),0);
        options_[0].active=on;options_[1].active=!on;
        optionsSelection_=on?0:1;
        interactionAudio_.play(InteractionAudio::Cue::Options);
        emit changed();
        break;
    }
    case OptionCommand::UserAutoLoginTarget: {
        const QString id=entry.value;
        const bool on=option.index==1;
        resetOptions();
        if(!profiles_.setAutoLogin(id,on))break;   // failed() raised the store's reason
        qInfo().noquote()<<"profiles: automatic login"<<(on?"on for":"off for")<<id
            <<"- stored autoLogin="<<profiles_.autoLoginId();
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        if(on) {
            QString name;
            for(const auto& profile:profiles_.profiles())if(profile.id==id)name=profile.name;
            showMessage(assets_.text("explore_plugin_full","msg_auto_login_set",
                            QString::fromUtf8("From now on, \"%1\" will be logged in automatically when the PS3™ system is started."))
                            .replace(QStringLiteral("%1"),name),MessageKind::Page);
        }
        emit changed();
        break;
    }
    case OptionCommand::Copy:
        if(optionIsLocalContent(entry) && entry.action==Action::File) {
            copySource_=entry.value;copyTitle_=entry.title;copyPlural_=false;
            openCopyDestinations(QFileInfo(entry.value).absolutePath(),{entry.value});
            interactionAudio_.play(InteractionAudio::Cue::Options);
            emit changed();
            break;
        }
        interactionAudio_.play(InteractionAudio::Cue::Error);
        emit changed();
        break;
    case OptionCommand::CopyTarget: {
        if(option.index<0 || option.index>=copyTargets_.size())break;
        const QString target=copyTargets_[option.index];
        const QStringList sources=copyPlural_?markedSources():QStringList{copySource_};
        if(sources.isEmpty())break;
        const QString title=copyPlural_?QObject::tr("%1 files").arg(sources.size()):copyTitle_;
        multiSelect_=false;multiSelectKind_.clear();checkedIds_.clear();copyPlural_=false;
        resetOptions();
        fileOps_.setAllowedRoots(libraryRoots());
        fileOpsRequest_=fileOps_.copy(sources,target);fileOpsKind_=QStringLiteral("copy");
        loading_=true;status_=assets_.text("explore_plugin_full","msg_copying","Copying...");
        busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();   // indeterminate until the backend totals the copy
        qInfo().noquote()<<"files: copy asked for"<<title<<"to"<<QDir::toNativeSeparators(target);
        emit changed();
        break;
    }
    case OptionCommand::CopyPlural:
        if(optionIsLocalContent(entry)) {
            resetOptions();
            startMultiSelect(QStringLiteral("copy"));
            emit changed();
            break;
        }
        interactionAudio_.play(InteractionAudio::Cue::Error);
        emit changed();
        break;
    case OptionCommand::DeletePlural:
        if(optionIsLocalContent(entry)) {
            resetOptions();
            startMultiSelect(QStringLiteral("delete"));
            emit changed();
            break;
        }
        interactionAudio_.play(InteractionAudio::Cue::Error);
        emit changed();
        break;
    case OptionCommand::SelectAll:
        for(const auto& row:entries())if(row.action==Action::File && optionIsLocalContent(row))checkedIds_.insert(row.id);
        status_=QObject::tr("%1 selected").arg(checkedIds_.size());
        interactionAudio_.play(InteractionAudio::Cue::Move);
        qInfo().noquote()<<"shell: multi-select select all marked="<<checkedIds_.size();
        emit changed();
        break;
    case OptionCommand::DeselectAll:
        checkedIds_.clear();
        status_=QObject::tr("%1 selected").arg(0);
        interactionAudio_.play(InteractionAudio::Cue::Move);
        qInfo().noquote()<<"shell: multi-select deselect all";
        emit changed();
        break;
    case OptionCommand::MultiSelectDecide: {
        const QStringList sources=markedSources();
        if(sources.isEmpty()) {
            interactionAudio_.play(InteractionAudio::Cue::Error);
            status_=QObject::tr("Mark at least one file first.");
            qInfo().noquote()<<"shell: multi-select decide refused (nothing marked)";
            emit changed();
            break;
        }
        if(multiSelectKind_==QLatin1String("copy")) {
            copyPlural_=true;copyTitle_.clear();
            const QString here=pages_.isEmpty()?QString():pages_.last().directory;
            openCopyDestinations(here,sources);
            emit changed();
        } else {
            resetOptions();
            // Reuse msg_del_content_ask ("The content will be deleted. Are you sure you want to continue?"):
            // the same generic string single Delete asks, so the plural confirm stays kind-agnostic (the
            // firmware's msg_del_images_ask is the Photo column's own wording).
            showConfirm(assets_.text("explore_plugin_full","msg_del_content_ask",
                            assets_.text("explore_plugin_full","msg_del_content_ask",QObject::tr("The content will be deleted.\nAre you sure you want to continue?"))),
                        QObject::tr("%1 files will be moved to the Recycle Bin.").arg(sources.size()),
                        [this]{runPluralDelete();});
            emit changed();
        }
        break;
    }
    case OptionCommand::MultiSelectCancel:
        resetOptions();
        exitMultiSelect();
        break;
    case OptionCommand::SaveDataCopy: {
        if(entry.localPath.isEmpty() || !QFileInfo(entry.localPath).isDir()){interactionAudio_.play(InteractionAudio::Cue::Error);emit changed();break;}
        const QString dest=saveBackupDir();
        if(!QDir().mkpath(dest)) {
            resetOptions();
            showMessage(assets_.text("explore_plugin_full","msg_copy","Copy"),tr("The backup folder %1 could not be created.").arg(QDir::toNativeSeparators(dest)),MessageKind::Page);
            emit changed();break;
        }
        const QString source=entry.localPath,title=entry.title;
        resetOptions();
        fileOps_.setAllowedRoots({QFileInfo(source).absolutePath(),dest});
        fileOpsRequest_=fileOps_.copy({source},dest);fileOpsKind_=QStringLiteral("copy");
        loading_=true;status_=assets_.text("explore_plugin_full","msg_copying","Copying...");
        busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
        qInfo().noquote()<<"savedata: copy asked for"<<title<<"to"<<QDir::toNativeSeparators(dest);
        emit changed();
        break;
    }
    case OptionCommand::SaveDataDelete: {
        if(!saveDeleteRefusal(entry).isEmpty()){interactionAudio_.play(InteractionAudio::Cue::Error);emit changed();break;}
        const QString path=entry.localPath,title=entry.title;
        resetOptions();
        // ps3_savedata_plugin asks before a delete; its own sentence where the flash has it, the generic one otherwise.
        showConfirm(assets_.text("ps3_savedata_plugin","msg_del_ask",
                        assets_.text("explore_plugin_full","msg_del_content_ask",QObject::tr("The content will be deleted.\nAre you sure you want to continue?"))),
                    tr("%1 is moved to the Recycle Bin.").arg(title),[this,path,title]{
            fileOps_.setAllowedRoots({QFileInfo(path).absolutePath()});
            fileOpsRequest_=fileOps_.deleteToRecycleBin({path});fileOpsKind_=QStringLiteral("delete");
            loading_=true;status_=assets_.text("explore_plugin_full","msg_deleting","Deleting...");
            busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
            qInfo().noquote()<<"savedata: delete asked for"<<title;
            emit changed();
        });
        emit changed();
        break;
    }
    case OptionCommand::Delete:
        if(optionIsLocalContent(entry) && deleteRefusal(entry).isEmpty()) {
            const Entry row=entry;
            resetOptions();
            deleteLocalFile(row);
            emit changed();
            break;
        }
        interactionAudio_.play(InteractionAudio::Cue::Error);
        qInfo().noquote()<<"shell: option unavailable"<<option.title<<option.note;
        emit changed();
        break;
    // The in-player rows. Choosing one keeps the panel open so the marker moves on the spot, which is
    // also what makes the state checkable from a capture; Circle is what closes it.
    case OptionCommand::SubtitlesOff:
        chooseSubtitleTrack(-1);
        notePlayerInfo("tex_i_subtitle",assets_.text("videoplayer_plugin","msg_off","Off"));
        refreshPlayerOptions();
        break;
    case OptionCommand::SubtitleTrack:
        chooseSubtitleTrack(option.index);
        notePlayerInfo("tex_i_subtitle",option.title);
        refreshPlayerOptions();
        break;
    case OptionCommand::SubtitleBurnIn:
        // Already burning this stream: nothing to re-open. Otherwise the title re-opens at the same point.
        if(jellyfinPlayback_.burnSubtitleIndex!=option.index)chooseJellyfinBurnIn(option.index);
        notePlayerInfo("tex_i_subtitle",option.title);
        break;
    case OptionCommand::AudioTrack:
        chooseAudioTrack(option.index);
        notePlayerInfo("tex_i_sound",option.title);
        break;
    case OptionCommand::RepeatMode:
        cycleMediaRepeat();
        refreshPlayerOptions();
        break;
    case OptionCommand::ToggleShuffle:
        toggleMediaShuffle();
        refreshPlayerOptions();
        break;
    }
}
void Shell::optionsClose() {
    touch();
    if(!optionsOpen_)return;
    if(optionsNested_) { // Circle steps back to the item list; the menu stays open
        // optionsParent_ is the same row vector that was on screen, so its `dividerBefore` flag survives the
        // nesting round-trip; the nested level itself is one group and carries no divider (H3).
        options_=optionsParent_;optionsParent_.clear();optionsNested_=false;optionsTitle_.clear();optionsSelection_=0;
        int groups=options_.isEmpty()?0:1;
        for(const auto& row:options_)if(row.dividerBefore)++groups;
        interactionAudio_.play(InteractionAudio::Cue::Back);
        qInfo().noquote()<<"shell: options back to item list groups="<<groups;
        emit changed();
        return;
    }
    dismissOptions();
}
void Shell::dismissOptions() {
    if(!optionsOpen_)return;
    resetOptions();
    interactionAudio_.play(InteractionAudio::Cue::Back);
    qInfo().noquote()<<"shell: options closed";
    emit changed();
}
// ---- The in-player panel: subtitles, audio tracks, repeat and shuffle -------------------------------
// The firmware's own video control panel is a single row of buttons in videoplayer_plugin.rco and it
// includes videoplayer_cp_subtitle_button, videoplayer_cp_audio_change_button and
// videoplayer_cp_repeat_button. Those three things are exactly what this panel offers, drawn with the
// XMB's right-hand options panel language (the item menu's own shape) instead of inventing a second
// overlay: rows, a marker on the current choice, Up/Down + Cross, Circle closes, and it owns input
// while it is up (view.cpp's key and pad blocks return early for it, exactly as for the item menu).
void Shell::buildPlayerOptions() {
    resetOptions();
    playerPanel_=true;
    // Three panels, never one mixed list (audit/VIDEO-PLAYER-PARITY-2026-11-16.md): the console's Audio and
    // Subtitle buttons are separate controls whose titles are the container's own msg_audio_change /
    // msg_subtitle_change; everything this build has beyond the console's control panel (quality, chapters,
    // speed, next episode, shuffle) lives in a panel the matrix reaches from its last, native-only slot.
    const bool wantSubtitles=playerPanelKind_==PlayerPanelKind::Subtitle;
    const bool wantAudio=playerPanelKind_==PlayerPanelKind::Audio;
    const bool wantExtras=playerPanelKind_==PlayerPanelKind::Extras;
    const bool wantChapters=playerPanelKind_==PlayerPanelKind::Chapters;
    optionsTitle_=wantChapters?QObject::tr("Chapters")
                 :wantSubtitles?assets_.text("videoplayer_plugin","msg_subtitle_change","Subtitle Options")
                 :wantAudio?assets_.text("videoplayer_plugin","msg_audio_change","Audio Options")
                 :QObject::tr("Native Extras");
    // A Jellyfin stream's tracks are the server's own MediaStreams; a local file's are the sidecars
    // beside it and what QMediaPlayer reports. The panel keeps the same honesty rule in both cases:
    // a track this build cannot switch is listed with the reason and cannot be chosen.
    const bool streamed=mediaProvider()=="Jellyfin" && !jellyfinPlayback_.streams.isEmpty();
    const int burning=streamed?jellyfinPlayback_.burnSubtitleIndex:-1;
    if(wantSubtitles)options_.push_back({assets_.text("videoplayer_plugin","msg_off","Off"),OptionCommand::SubtitlesOff,-1,true,subtitleTrackIndex_<0 && burning<0,{}});
    if(wantSubtitles && streamed) {
        int seen=0;
        for(const auto& stream:jellyfinPlayback_.streams) {
            if(stream.type!="Subtitle")continue;
            if(!isEnglishSubtitle(stream))continue;   // only English subtitles, text and PGS alike
            ++seen;
            MenuOption row{QObject::tr("Subtitles %1: %2").arg(seen).arg(stream.title),OptionCommand::SubtitleTrack};
            row.index=-1;row.enabled=false;
            // A text stream (IsTextSubtitleStream) is fetched from the server as SRT and drawn like a sidecar.
            // An image stream is either fetched as PGS (.sup) and drawn by the client, or, when that is not
            // possible (VobSub/DVB, or a PGS stream the server would not deliver), burned in by the server.
            const QString key=jellyfinSubtitleKey(stream.index);
            int track=-1;
            for(int i=0;i<subtitleTracks_.size();++i)if(subtitleTracks_[i].path==key){track=i;break;}
            if(!stream.text) {
                const bool clientPgs=track>=0 && subtitleTracks_[track].image && subtitleTracks_[track].error.isEmpty()
                    && !jellyfinSubtitleErrors_.contains(stream.index);
                if(clientPgs && burning!=stream.index) {
                    const auto& image=subtitleTracks_[track];
                    row.index=track;row.enabled=true;row.active=track==subtitleTrackIndex_;
                    if(image.images)row.note=QObject::tr("From the server as PGS - %1 pictures, drawn over the video").arg(image.images->size());
                    else if(image.decoding)row.note=QObject::tr("Loading this PGS stream from the server and decoding it.");
                    else row.note=QObject::tr("PGS: fetched from the server as .sup when chosen and drawn over the video.");
                } else {
                    row.command=OptionCommand::SubtitleBurnIn;row.index=stream.index;row.enabled=true;row.active=burning==stream.index;
                    QString why=jellyfinSubtitleErrors_.value(stream.index);
                    if(why.isEmpty() && track>=0)why=subtitleTracks_[track].error;
                    if(why.isEmpty())why=QObject::tr("%1 pictures cannot be fetched from the server").arg(stream.codec);
                    row.note=row.active
                        ?QObject::tr("Burned in by the server (transcode). Subtitles Off returns to the original stream.")
                        :QObject::tr("%1; choosing it re-opens the title with the server burning it in (transcode).").arg(why);
                }
            } else if(jellyfinSubtitleErrors_.contains(stream.index)) {
                row.note=jellyfinSubtitleErrors_.value(stream.index);
            } else if(track<0 || subtitleTracks_[track].cues.isEmpty()) {
                row.note=QObject::tr("Loading this subtitle stream from the server.");
            } else {
                row.index=track;row.enabled=true;row.active=track==subtitleTrackIndex_;
                row.note=QObject::tr("From the server as SRT - %1 cues").arg(subtitleTracks_[track].cues.size());
            }
            options_.push_back(row);
        }
        if(!seen) {
            MenuOption row{QObject::tr("Subtitles: none in this stream"),OptionCommand::SubtitlesOff};
            row.enabled=false;
            row.note=QObject::tr("The server's PlaybackInfo lists no subtitle stream for this item.");
            options_.push_back(row);
        }
    } else if(wantSubtitles && subtitleTracks_.isEmpty()) {
        MenuOption row{QObject::tr("Subtitles: none found"),OptionCommand::SubtitlesOff};
        row.enabled=false;
        row.note=mediaProvider()=="Jellyfin"
            ?QObject::tr("Streamed media: sidecar subtitles are read for local video files only.")
            :QObject::tr("No .srt, .vtt, .sup or .idx/.sub beside this video, and the player reports no embedded subtitle stream.");
        options_.push_back(row);
    } else if(wantSubtitles) {
        for(int i=0;i<subtitleTracks_.size();++i) {
            const auto& track=subtitleTracks_[i];
            MenuOption row{QObject::tr("Subtitles: %1").arg(track.name),OptionCommand::SubtitleTrack};
            row.index=i;row.active=i==subtitleTrackIndex_;
            if(track.embedded>=0) {
                row.note=QObject::tr("Embedded in the file; the player decodes it and the text is drawn over the video. A picture-based stream may show nothing.");
            } else if(track.image) {
                // Pictures are decoded when the track is chosen; the row says which stage it is in.
                const QString file=QFileInfo(track.source).fileName();
                if(!track.error.isEmpty()){row.enabled=false;row.active=false;row.note=QObject::tr("%1: %2").arg(file,track.error);}
                else if(track.images)row.note=QObject::tr("%1 - %2 pictures%3").arg(file).arg(track.images->size())
                    .arg(track.note.isEmpty()?QString{}:QStringLiteral(", ")+track.note);
                else if(track.decoding)row.note=QObject::tr("%1 - decoding the pictures").arg(file);
                else row.note=QObject::tr("%1 - %2 picture subtitles, decoded when chosen").arg(file,track.format=="sup"?QStringLiteral("PGS"):QStringLiteral("VobSub"));
            } else {
                row.note=QObject::tr("%1 - %2 cues, %3").arg(QFileInfo(track.path).fileName())
                    .arg(track.cues.size()).arg(track.skipped>0?QObject::tr("%1 block(s) skipped").arg(track.skipped):QObject::tr("all blocks read"));
            }
            options_.push_back(row);
        }
    }
    // What the player itself reports, never a list this build invents.
    if(wantAudio)refreshAudioTracks();
    if(wantAudio && streamed) {
        int seen=0,audioCount=0;
        for(const auto& stream:jellyfinPlayback_.streams)if(stream.type=="Audio")++audioCount;
        // A transcode carries one audio stream, and a player may report fewer tracks than the server lists: in both
        // cases the server, not the player, switches (it re-opens the title with that stream at the same point).
        const bool serverAudio=audioCount>1 && (jellyfinPlayback_.playMethod!="DirectPlay" || audioCount>audioTracks_.size());
        const int activeServerAudio=jellyfinPlayback_.audioStreamIndex>=0?jellyfinPlayback_.audioStreamIndex
            :jfplayer::pickAudioStream(jellyfinPlayback_.streams,-1);
        for(const auto& stream:jellyfinPlayback_.streams) {
            if(stream.type!="Audio")continue;
            ++seen;
            MenuOption row{QObject::tr("Audio %1: %2").arg(seen).arg(stream.title),OptionCommand::AudioTrack};
            row.index=seen-1;row.active=(seen-1)==activeAudioTrack_;
            if(serverAudio) {
                row.command=OptionCommand::JellyfinAudioStream;row.index=stream.index;row.active=stream.index==activeServerAudio;
                row.note=QObject::tr("The server re-opens this title with this audio track, at the same point.");
            } else if(seen-1>=audioTracks_.size()) {
                row.enabled=false;
                row.note=QObject::tr("The player reports %1 audio track(s) for this stream, so the server's track %2 cannot be selected.")
                    .arg(audioTracks_.size()).arg(seen);
            } else if(!audioTracks_[seen-1].switchable) {
                row.enabled=false;row.note=audioTracks_[seen-1].reason;
            } else if(audioTracks_.size()>1) {
                row.note=QObject::tr("Selects track %1 of the %2 the player reports.").arg(seen).arg(audioTracks_.size());
            }
            options_.push_back(row);
        }
        if(!seen) {
            MenuOption row{QObject::tr("Audio: none in this stream"),OptionCommand::AudioTrack};
            row.enabled=false;
            row.note=QObject::tr("The server's PlaybackInfo lists no audio stream for this item.");
            options_.push_back(row);
        }
    } else if(wantAudio && audioTracks_.isEmpty()) {
        MenuOption row{QObject::tr("Audio: not reported"),OptionCommand::AudioTrack};
        row.enabled=false;
        row.note=QObject::tr("The media backend reports no audio track for this file, so there is nothing to choose.");
        options_.push_back(row);
    } else if(wantAudio) {
        for(int i=0;i<audioTracks_.size();++i) {
            MenuOption row{QObject::tr("Audio %1: %2").arg(i+1).arg(audioTracks_[i].label),OptionCommand::AudioTrack};
            row.index=i;row.active=i==activeAudioTrack_;
            row.enabled=audioTracks_[i].switchable;row.note=audioTracks_[i].reason;
            if(row.note.isEmpty() && audioTracks_.size()==1)
                row.note=QObject::tr("The player reports one audio track, so there is no second track to switch to.");
            options_.push_back(row);
        }
    }
    if(wantChapters)appendChapterRows();
    if(wantExtras && mediaProvider()=="Jellyfin" && !jellyfinAudio_.value(jellyfinPlayback_.itemId)) {
        MenuOption quality{QObject::tr("Quality: %1").arg(jellyfinQualityText()),OptionCommand::JellyfinQuality};
        quality.note=QObject::tr("Choosing another re-opens this title at the same point.");
        options_.push_back(quality);
    }
    if(wantExtras && mediaChapters_.size()>1) {
        const int at=jfplayer::chapterIndexAt(mediaChapters_,player_->position());
        MenuOption chapters{QObject::tr("Chapters: %1 of %2").arg(std::max(at,0)+1).arg(mediaChapters_.size()),OptionCommand::PlayerChapters};
        chapters.note=QObject::tr("Jump to a chapter. Next and Previous skip chapters too.");
        options_.push_back(chapters);
    }
    // Speed: set on the player and read back. There is no audio delay row: Qt Multimedia has no such setting.
    if(wantExtras && !photoOpen()) {
        MenuOption speed{QObject::tr("Speed: %1").arg(jfplayer::speedLabel(mediaSpeed_)),OptionCommand::PlayerSpeed};
        speed.note=QObject::tr("0.5x to 2x. The player is asked and the panel reads the rate back.");
        options_.push_back(speed);
    }
    if(wantExtras && mediaProvider()=="Jellyfin" && jellyfinKinds_.value(jellyfinPlayback_.itemId)==QLatin1String("Episode") && !jellyfinSeries_.value(jellyfinPlayback_.itemId).isEmpty()) {
        MenuOption autoplay{QObject::tr("Play Next Episode: %1").arg(autoplayNextEnabled()?QObject::tr("On"):QObject::tr("Off")),OptionCommand::ToggleAutoplayNext};
        autoplay.note=QObject::tr("When an episode ends, count down to the server's next one. Circle cancels the countdown.");
        options_.push_back(autoplay);
    }
    // Repeat is the console's own control-panel button (cycled there and on R); only Shuffle, which the
    // console's video panel does not have, is a native row.
    if(wantExtras) {
        MenuOption shuffle{QObject::tr("Shuffle: %1").arg(preferences_.value("media/shuffle").toBool()?QObject::tr("On"):QObject::tr("Off")),
            OptionCommand::ToggleShuffle};
        shuffle.note=QObject::tr("Also on the M key and the pad's X button while a video plays.");
        options_.push_back(shuffle);
    }
}
void Shell::refreshPlayerOptions() {
    if(!optionsOpen_ || !playerPanel_)return;
    const int keepCommand=options_.isEmpty()?-1:int(options_.value(optionsSelection_).command);
    const int keepIndex=options_.value(optionsSelection_).index;
    buildPlayerOptions(); // resets the list (and with it the open flag); the panel stays up
    optionsOpen_=true;
    optionsSelection_=0;
    for(int i=0;i<options_.size();++i)
        if(int(options_[i].command)==keepCommand && options_[i].index==keepIndex){optionsSelection_=i;break;}
    optionsSelection_=std::clamp(optionsSelection_,0,std::max(0,int(options_.size())-1));
    emit changed();
}
// Sidecar subtitles. The file's own sidecar choice is remembered for the session, the cue is looked up
// against the player's position on demand (so it is right even when the backend's position signals are
// coarse), and a change is traced only when the cue actually changes.
void Shell::prepareSubtitles(const QString& path) {
    subtitleTracks_.clear();subtitleTrackIndex_=-1;subtitleCueNumber_=0;subtitleMediaPath_=path;++subtitleGeneration_;
    audioTracks_.clear();audioRejected_.clear();activeAudioTrack_=-1;
    if(path.isEmpty())return;
    const auto discovery=subtitles::discover(path);
    subtitleTracks_=discovery.tracks;
    appendEmbeddedSubtitles();   // the streams inside the file follow the sidecars
    for(const auto& reason:discovery.rejected)qWarning().noquote()<<"subtitle: ignored"<<reason;
    if(subtitleLog_) {
        if(subtitleTracks_.isEmpty())qInfo().noquote()<<"subtitle: no sidecar beside"<<QFileInfo(path).fileName();
        for(const auto& track:subtitleTracks_)
            if(track.image)qInfo().noquote()<<"subtitle: image sidecar"<<QFileInfo(track.path).fileName()<<track.format
                <<track.bytes<<"bytes; name"<<track.name<<"(decoded when chosen)";
            else qInfo().noquote()<<"subtitle: sidecar"<<QFileInfo(track.path).fileName()<<track.format<<track.cues.size()
                <<"cues"<<track.bytes<<"bytes; skipped"<<track.skipped<<"; name"<<track.name;
    }
    // The same file plays again: its own choice comes back. A file this session has not seen starts on
    // the default sidecar (the untagged one, or the first), which is what a player does with one
    // matching subtitle file, and never on nothing at all.
    if(!subtitleChoice_.contains(path)) {   // the choice this file was last played with (media/choices)
        const auto remembered=recallChoice();
        if(remembered.subtitle==-1)subtitleChoice_.insert(path,QString{});
        else if(remembered.subtitle>=0 && remembered.subtitle<subtitleTracks_.size())subtitleChoice_.insert(path,subtitleTracks_[remembered.subtitle].path);
    }
    QString chosen;
    if(subtitleChoice_.contains(path)) {
        chosen=subtitleChoice_.value(path);
        if(subtitleLog_)qInfo().noquote()<<"subtitle: session choice for this file is"
            <<(chosen.isEmpty()?"Off":QFileInfo(chosen).fileName());
    } else if(!subtitleTracks_.isEmpty() && subtitleTracks_.first().embedded<0) {   // a sidecar is the default; an embedded stream never is
        chosen=subtitleTracks_.first().path;
        if(subtitleLog_)qInfo().noquote()<<"subtitle: auto-selected"<<QFileInfo(chosen).fileName()
            <<"(first time this file plays; Subtitles Off is remembered if chosen)";
    }
    int index=-1;
    for(int i=0;i<subtitleTracks_.size();++i)if(subtitleTracks_[i].path==chosen){index=i;break;}
    applySubtitleTrack(index);
}
void Shell::applySubtitleTrack(int index) {
    if(index<0 || index>=subtitleTracks_.size())index=-1;
    subtitleTrackIndex_=index;subtitleCueNumber_=0;
    // An embedded stream is drawn from the text the player decodes; any other choice turns the player's own stream off.
    if(!jellyfinQueue_ && mediaOpen_) {
        const int stream=index>=0?subtitleTracks_[index].embedded:-1;
        embeddedSubtitleText_.clear();embeddedCueNumber_=0;
        if(stream>=0 || player_->activeSubtitleTrack()>=0)player_->setActiveSubtitleTrack(stream);
    }
    // Per-file memory for this session: a path, or empty for the explicit Off.
    if(!subtitleMediaPath_.isEmpty())
        subtitleChoice_.insert(subtitleMediaPath_,index<0?QString{}:subtitleTracks_[index].path);
    if(subtitleLog_)
        qInfo().noquote()<<(index<0?"subtitle: off":QString("subtitle: track %1 (%2)").arg(
            QFileInfo(subtitleTracks_[index].path).fileName(),subtitleTracks_[index].name));
    // An image track's pictures are produced now, off the GUI thread: a sidecar is read and decoded on a
    // worker, a server PGS stream is fetched first (its bytes start the same decode when they arrive).
    if(index>=0 && subtitleTracks_[index].image && !subtitleTracks_[index].images && !subtitleTracks_[index].decoding
        && subtitleTracks_[index].error.isEmpty()) {
        auto& track=subtitleTracks_[index];
        if(!track.source.isEmpty())startImageDecode(index);
        else if(jellyfinQueue_ && !jellyfinPlayback_.itemId.isEmpty()) {
            const int stream=track.path.section('#',-1).toInt();
            track.decoding=true;
            jellyfinSubtitleRequests_.insert(jellyfin_.subtitleImage(jellyfinPlayback_.itemId,jellyfinPlayback_.mediaSourceId,stream),stream);
            qInfo().noquote()<<"jellyfin: fetching PGS subtitle stream"<<stream<<"as .sup";
        }
    }
    emit changed();
}
void Shell::startImageDecode(int index,const QByteArray& bytes) {
    if(index<0 || index>=subtitleTracks_.size())return;
    auto& track=subtitleTracks_[index];
    if(!track.image || track.images || track.decoding || !track.error.isEmpty())return;
    if(track.source.isEmpty() && bytes.isEmpty())return;   // a server stream decodes once its bytes are here
    track.decoding=true;
    const QString key=track.path,format=track.format,source=track.source,aux=track.auxPath;
    const int vobsub=track.vobsubIndex;
    const quint64 generation=subtitleGeneration_;
    auto* watcher=new QFutureWatcher<subtitles::ImageDecode>(this);
    connect(watcher,&QFutureWatcher<subtitles::ImageDecode>::finished,this,[this,watcher,key,generation]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(generation!=subtitleGeneration_)return;   // the film (or its track list) changed meanwhile
        int found=-1;
        for(int i=0;i<subtitleTracks_.size();++i)if(subtitleTracks_[i].path==key){found=i;break;}
        if(found<0)return;
        auto& done=subtitleTracks_[found];
        done.decoding=false;done.decodeMs=result.milliseconds;
        if(!result.cues) {
            done.error=result.error;
            qWarning().noquote()<<"subtitle: cannot decode"<<done.name<<"-"<<done.error;
            // The chosen track turned out unusable: nothing is drawn, so the panel must not claim it.
            if(found==subtitleTrackIndex_){subtitleTrackIndex_=-1;subtitleCueNumber_=0;}
        } else {
            done.images=result.cues;done.note=result.note;
            if(result.bytes>0)done.bytes=result.bytes;
            qInfo().noquote()<<"subtitle: decoded"<<done.name<<done.images->size()<<"pictures from"<<result.bytes<<"bytes in"
                <<result.milliseconds<<"ms (worker thread)"<<(result.note.isEmpty()?QString{}:QStringLiteral("; ")+result.note);
        }
        refreshPlayerOptions();
        emit changed();
    });
    if(subtitleLog_)qInfo().noquote()<<"subtitle: decoding"<<track.name<<"on a worker thread";
    watcher->setFuture(QtConcurrent::run([format,source,aux,vobsub,bytes]{
        return subtitles::decodeImage(format,source,aux,vobsub,bytes);
    }));
}
QString Shell::subtitleFile() const {
    return subtitleTrackIndex_<0?QString{}:subtitleTracks_.value(subtitleTrackIndex_).path;
}
QString Shell::subtitleLabel() const {
    return subtitleTrackIndex_<0?QString{}:subtitleTracks_.value(subtitleTrackIndex_).name;
}
const ImageCue* Shell::subtitleImageCue() {
    if(subtitleTrackIndex_<0 || subtitleTrackIndex_>=subtitleTracks_.size())return nullptr;
    const auto& track=subtitleTracks_[subtitleTrackIndex_];
    if(!track.image || !track.images)return nullptr;
    const qint64 at=player_->position();
    const ImageCue* cue=xmb::cueAt(*track.images,at);
    const int number=cue?int(cue-track.images->constData())+1:0;
    // The same show/hide trace as a text cue, so a scripted run can prove which picture was up.
    if(number!=subtitleCueNumber_) {
        subtitleCueNumber_=number;
        if(subtitleLog_) {
            if(!cue)qInfo().noquote()<<"subtitle: picture cleared at"<<at<<"ms";
            else qInfo().noquote()<<"subtitle: picture"<<number<<"at"<<at<<"ms"
                <<QString("(%1-%2 ms) %3x%4 at %5,%6 on %7x%8%9").arg(cue->startMs).arg(cue->endMs)
                    .arg(cue->rect.width()).arg(cue->rect.height()).arg(cue->rect.x()).arg(cue->rect.y())
                    .arg(cue->videoSize.width()).arg(cue->videoSize.height()).arg(cue->forced?" forced":"");
        }
    }
    return cue;
}
QString Shell::subtitleCueText() {
    if(subtitleTrackIndex_<0 || subtitleTrackIndex_>=subtitleTracks_.size()){subtitleCueNumber_=0;return {};}
    if(subtitleTracks_[subtitleTrackIndex_].embedded>=0){subtitleCueNumber_=embeddedSubtitleText_.isEmpty()?0:embeddedCueNumber_;return embeddedSubtitleText_;}
    if(subtitleTracks_[subtitleTrackIndex_].image){subtitleImageCue();return {};}
    const auto& cues=subtitleTracks_[subtitleTrackIndex_].cues;
    const qint64 at=player_->position();
    const int index=subtitles::cueAt(cues,at);
    const int number=index<0?0:index+1;
    if(number!=subtitleCueNumber_) {
        subtitleCueNumber_=number;
        if(subtitleLog_) {
            if(index<0)qInfo().noquote()<<"subtitle: cue cleared at"<<at<<"ms";
            else qInfo().noquote()<<"subtitle: cue"<<number<<"at"<<at<<"ms"
                <<QString("(%1-%2 ms)").arg(cues[index].start).arg(cues[index].end)
                <<cues[index].text.left(80).replace('\n',QChar(' '));
        }
    }
    return index<0?QString{}:cues[index].text;
}
int Shell::subtitleCueNumber() {
    subtitleCueText(); // the lookup above is the single authority for both the number and the text
    return subtitleCueNumber_;
}
void Shell::chooseSubtitleTrack(int index) {
    if(subtitleLog_)qInfo().noquote()<<"subtitle: choose index"<<index<<"current"<<subtitleTrackIndex_
        <<"tracks"<<subtitleTracks_.size()<<"mediaOpen"<<mediaOpen_<<"photo"<<photoOpen()
        <<(jellyfinQueue_?QStringLiteral(" jellyfin"):QStringLiteral(" local"))
        <<(jellyfinPlayback_.burnSubtitleIndex>=0?QStringLiteral(" burn=%1").arg(jellyfinPlayback_.burnSubtitleIndex):QString{});
    if(!mediaOpen_ || photoOpen())return;
    if(index<-1 || index>=subtitleTracks_.size())return;
    // Leaving a server burn-in (Off, or a track the client draws) means re-opening the original stream;
    // the choice is recorded first so the re-opened title comes back on it.
    if(jellyfinQueue_ && jellyfinPlayback_.burnSubtitleIndex>=0) {
        subtitleChoice_.insert(subtitleMediaPath_,index<0?QString{}:subtitleTracks_[index].path);
        noteSubtitleChoice(index);
        chooseJellyfinBurnIn(-1);
        return;
    }
    if(index==subtitleTrackIndex_)return; // already the choice: nothing to do, nothing to claim
    applySubtitleTrack(index);
    noteSubtitleChoice(index);
    interactionAudio_.play(index<0?InteractionAudio::Cue::Back:InteractionAudio::Cue::Confirm);
}
// Audio tracks. QMediaPlayer reports them and takes setActiveAudioTrack(); whether the backend honours
// it is a fact only the read-back can establish, so a row is marked unavailable the moment the player's
// own activeAudioTrack() does not follow the request, and the reason is carried into the panel.
void Shell::refreshAudioTracks() {
    audioTracks_.clear();activeAudioTrack_=-1;
    if(!mediaOpen_ || photoOpen())return;
    const auto reported=player_->audioTracks();
    for(int i=0;i<reported.size();++i) {
        const auto& data=reported[i];
        QString label=data.value(QMediaMetaData::Language).toString().trimmed();
        const QString codec=data.value(QMediaMetaData::AudioCodec).toString().trimmed();
        if(label.isEmpty())label=data.value(QMediaMetaData::Title).toString().trimmed();
        if(label.isEmpty())label=codec;
        else if(!codec.isEmpty())label+=" ("+codec+")";
        if(label.isEmpty())label=assets_.text("explore_plugin_full","msg_track_number_value",QObject::tr("Track %1")).arg(i+1);
        AudioTrackInfo track;
        track.label=label;
        if(audioRejected_.contains(i)){track.switchable=false;track.reason=audioRejected_.value(i);}
        audioTracks_.push_back(track);
    }
    activeAudioTrack_=player_->activeAudioTrack();
    if(activeAudioTrack_>=audioTracks_.size())activeAudioTrack_=-1;
    if(subtitleLog_) {
        QStringList labels;for(const auto& track:audioTracks_)labels<<track.label;
        qInfo().noquote()<<"audio: player reports"<<audioTracks_.size()<<"track(s); active"
            <<(activeAudioTrack_<0?QString("not reported"):QString::number(activeAudioTrack_+1))
            <<labels.join('|');
    }
}
void Shell::chooseAudioTrack(int index) {
    if(!mediaOpen_ || photoOpen() || index<0 || index>=audioTracks_.size())return;
    if(index==activeAudioTrack_)return;
    if(!audioTracks_[index].switchable)return;
    player_->setActiveAudioTrack(index);
    if(player_->activeAudioTrack()==index) {
        activeAudioTrack_=index;noteAudioChoice(index);
        if(subtitleLog_)qInfo().noquote()<<"audio: switched to track"<<index+1<<audioTracks_[index].label;
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        refreshPlayerOptions();
        return;
    }
    // A backend may apply the selection on its next demux step, so the failure is only declared after
    // one more read rather than on the immediate one. The file is re-checked, so a rejection can never
    // land on a track list that belongs to a different file.
    const QString file=subtitleMediaPath_;
    QTimer::singleShot(400,this,[this,index,file]{
        if(!mediaOpen_ || file!=subtitleMediaPath_ || index>=audioTracks_.size())return;
        const int after=player_->activeAudioTrack();
        if(after==index) {
            activeAudioTrack_=index;noteAudioChoice(index);
            if(subtitleLog_)qInfo().noquote()<<"audio: switched to track"<<index+1<<audioTracks_[index].label;
        } else {
            const QString reason=QObject::tr("This media backend did not switch: it still reports track %1.").arg(after+1);
            audioRejected_.insert(index,reason);
            audioTracks_[index].switchable=false;audioTracks_[index].reason=reason;
            qWarning().noquote()<<"audio: cannot switch to track"<<index+1<<"- the player still reports"
                <<(after<0?QString("no track"):QString::number(after+1));
        }
        refreshPlayerOptions();
    });
    emit changed();
}
// Playback speed (audit/JELLYFIN-PLAYER.md phase 2). QMediaPlayer::setPlaybackRate takes the rate and the read-back is what the panel
// shows, so a backend that keeps its old rate is reported as it is. There is no audio delay (A/V sync offset): Qt Multimedia exposes
// no such setting on QMediaPlayer or QAudioOutput, so no row is offered.
void Shell::openSpeedList() {
    optionsParent_=options_;optionsNested_=true;optionsTitle_=assets_.text("videoeditor_plugin","msg_playback_speed_video_editor",tr("Playback Speed"));
    options_.clear();optionsSelection_=0;
    const auto& steps=jfplayer::speedSteps();
    for(int i=0;i<steps.size();++i) {
        MenuOption row{jfplayer::speedLabel(steps[i]),OptionCommand::PlayerSpeedTarget};
        row.index=i;row.active=std::abs(steps[i]-mediaSpeed_)<0.001;
        row.note=steps[i]==1.0?tr("Normal speed."):tr("The player is asked for this rate and the panel then reads it back.");
        if(row.active)optionsSelection_=i;
        options_.push_back(row);
    }
    interactionAudio_.play(InteractionAudio::Cue::Options);
    emit changed();
}
void Shell::chooseSpeed(int index) {
    const auto& steps=jfplayer::speedSteps();
    if(index<0 || index>=steps.size() || !mediaOpen_ || photoOpen())return;
    const double wanted=steps[index];
    resetOptions();
    player_->setPlaybackRate(wanted);
    const double got=player_->playbackRate();
    mediaSpeed_=got>0?got:1.0;
    if(std::abs(got-wanted)<0.01) {
        qInfo().noquote()<<"media: playback speed"<<jfplayer::speedLabel(wanted);
        notify(QStringLiteral("Playback"),tr("Speed: %1").arg(jfplayer::speedLabel(wanted)),{},false);
    } else {
        qWarning().noquote()<<"media: playback speed"<<jfplayer::speedLabel(wanted)<<"requested; the player reports"<<got;
        notify(QStringLiteral("Playback"),tr("This player kept %1 instead of %2.").arg(jfplayer::speedLabel(mediaSpeed_),jfplayer::speedLabel(wanted)),{},false);
    }
    interactionAudio_.play(InteractionAudio::Cue::Confirm);
    emit changed();
}
// Embedded subtitle streams of a local file. QMediaPlayer reports them (subtitleTracks) and takes setActiveSubtitleTrack; the text of
// the active one reaches the video sink (subtitleTextChanged) and is drawn like a sidecar cue. They follow the sidecars in
// subtitleTracks_, so the per-title choice (an index into that list, media/choices) covers both. Called again if the player reports
// its tracks after the media loaded.
void Shell::appendEmbeddedSubtitles() {
    if(jellyfinQueue_ || !mediaOpen_ || photoOpen())return;
    const QString active=subtitleTrackIndex_>=0 && subtitleTrackIndex_<subtitleTracks_.size()?subtitleTracks_[subtitleTrackIndex_].path:QString{};
    for(int i=int(subtitleTracks_.size())-1;i>=0;--i)if(subtitleTracks_[i].embedded>=0)subtitleTracks_.remove(i);
    const auto reported=player_->subtitleTracks();
    for(int i=0;i<reported.size() && i<16;++i) {
        QString label=reported[i].value(QMediaMetaData::Language).toString().trimmed();
        const QString title=reported[i].value(QMediaMetaData::Title).toString().trimmed();
        if(label.isEmpty())label=title;
        else if(!title.isEmpty() && title.compare(label,Qt::CaseInsensitive)!=0)label+=" ("+title+")";
        if(label.isEmpty())label=assets_.text("explore_plugin_full","msg_track_number_value",tr("Track %1")).arg(i+1);
        subtitles::Track track;
        track.embedded=i;track.path=QStringLiteral("embedded#%1").arg(i);track.name=tr("%1 (embedded)").arg(label);track.format=QStringLiteral("embedded");
        subtitleTracks_.push_back(track);
    }
    subtitleTrackIndex_=-1;
    for(int i=0;i<subtitleTracks_.size();++i)if(!active.isEmpty() && subtitleTracks_[i].path==active)subtitleTrackIndex_=i;
    if(subtitleLog_)qInfo().noquote()<<"subtitle: the player reports"<<reported.size()<<"embedded subtitle stream(s)";
}
// After a late report of the embedded streams: bring back what this title was last played with when that is one of them.
void Shell::applyEmbeddedSubtitleChoice() {
    if(jellyfinQueue_ || subtitleTrackIndex_>=0 || subtitleMediaPath_.isEmpty())return;
    const auto remembered=recallChoice();
    if(remembered.subtitle>=0 && remembered.subtitle<subtitleTracks_.size() && subtitleTracks_[remembered.subtitle].embedded>=0)
        applySubtitleTrack(remembered.subtitle);
}
void Shell::showEntryInformation(const Entry& entry) {
    // Empty save-data utility rows are notices/commands, not saves with metadata to inspect.
    if(entry.id.startsWith("savedata:")) {
        if(!entry.value.isEmpty() && entry.action==Action::Information) {
            showMessage(entry.title,entry.value,MessageKind::Info);
            qInfo().noquote()<<"shell: options information title="<<entry.title<<"(savedata entry)";
            return;
        }
        showMessage(entry.title,entry.detail,MessageKind::Page);
        return;
    }
    if(entry.setting==QLatin1String("appearance/theme")) {
        const QString themeFile=entry.action==Action::SetSetting?entry.option.toString():theme_.path;
        if(!themeFile.isEmpty() && QFileInfo::exists(themeFile)) {
            QString err;
            const P3t p3t=P3t::load(themeFile,&err);
            if(!p3t.isNull()) {
                QStringList rows;
                const QString locName=p3t.localizedName();
                rows<<QObject::tr("Name: %1").arg(locName.isEmpty()?entry.title:locName);
                if(!p3t.author().isEmpty())rows<<QObject::tr("Author: %1").arg(p3t.author());
                if(!p3t.infoVersion().isEmpty())rows<<assets_.text("sysconf_plugin","msg_ver",QObject::tr("Version %1")).arg(p3t.infoVersion());
                if(!p3t.genre().isEmpty())rows<<QObject::tr("Genre: %1").arg(p3t.genre());
                if(!p3t.comment().isEmpty())rows<<QObject::tr("Comment: %1").arg(p3t.comment());
                if(!p3t.url().isEmpty())rows<<QObject::tr("URL: %1").arg(p3t.url());
                rows<<QObject::tr("Backgrounds: %1%2").arg(p3t.backgrounds().size())
                    .arg(p3t.hasScene()?QObject::tr(" (+ Dynamic RAF Scene)"):QString{});
                rows<<QObject::tr("Icons: %1").arg(p3t.icons().size());
                rows<<QObject::tr("Sound Effects: %1").arg(p3t.soundRoles().size());
                if(!p3t.fontSelectionName().isEmpty())rows<<QObject::tr("Font: %1").arg(p3t.fontSelectionName());
                if(!p3t.colorSelectionName().isEmpty())rows<<QObject::tr("Color: %1").arg(p3t.colorSelectionName());
                rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(themeFile);
                showMessage(locName.isEmpty()?entry.title:locName,rows.join('\n'),MessageKind::Info);
                qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size()<<"(theme)";
                return;
            }
        }
    }
    // The firmware's information page (D5; audit/DIALOGS-FIRMWARE.md 2.5) labels its rows with its own
    // strings from explore_plugin_full: Format, Size, Created, Filmed, Resolution, Details, plus Unknown
    // and "-" for values the system does not have. There is no firmware string for a filesystem path or
    // for a "Kind", so the type goes in the Format row and the path is the one row marked native.
    const auto label=[this](const char* key,const char* fallback){return assets_.text("explore_plugin_full",key,fallback);};
    const QString unknown=label("msg_info_unknown","Unknown");
    const auto row=[&label](const char* key,const char* fallback,const QString& value){
        return label(key,fallback)+": "+value;};
    // A Download Management row already carries its own information page (State, Progress, the pause/
    // resume note), so the panel shows that page rather than wrapping it in the generic rows.
    if(entry.id.startsWith("download:")) {
        showMessage(!entry.setting.isEmpty()?entry.setting:entry.id.startsWith(QLatin1String("download:release:"))?entry.title:entry.value,MessageKind::Info);
        qInfo().noquote()<<"shell: options information title="<<entry.title<<"(download page)";
        return;
    }
    // Continue Watching carries the facts this page should show from its own record: when the position was
    // written, how long the title is, and - for a row whose file is gone - why it cannot be played.
    if(entry.id=="continue" || entry.id.startsWith("continue:")) {
        QStringList rows;
        rows<<row("msg_format","Format",entryKind(entry));
        if(entry.id=="continue") {
            rows<<QObject::tr("Items: %1").arg(rememberedResumeCount());
            rows<<QObject::tr("Note: a position is kept only while a title is half-watched, and a finished title is removed.");
        } else {
            if(!entry.value.isEmpty())rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(entry.value);
            const auto record=resumeMap(preferences_.value("media/resume").toString())
                .value(entry.id.mid(QStringLiteral("continue:").size())).toObject();
            if(!record.isEmpty()) {
                rows<<QObject::tr("Position: %1").arg(MediaControls::formatTime(qint64(record.value("ms").toDouble(0))));
                if(record.value("dur").toDouble(0)>0)
                    rows<<QObject::tr("Duration: %1").arg(MediaControls::formatTime(qint64(record.value("dur").toDouble(0))));
                const auto at=QDateTime::fromSecsSinceEpoch(qint64(record.value("at").toDouble(0)));
                if(at.isValid())rows<<row("msg_created_date_time","Created",at.toString("yyyy/MM/dd HH:mm"));
                rows<<QObject::tr("Remembered as: %1").arg(entry.id.mid(QStringLiteral("continue:").size()));
            }
            rows<<QObject::tr("State: ")+(QFileInfo::exists(entry.value)
                ?QObject::tr("the file is on disk and resumes at this position")
                :QObject::tr("the file is no longer on disk; Triangle removes this row"));
        }
        showMessage(entry.title,rows.join('\n'),MessageKind::Info);
        qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size()<<"(continue watching)";
        return;
    }
    // A Steam Store row is neither a file nor a folder: Size, Created and Format would all read Unknown or Item. Its
    // facts are the price (the row's description) and where the purchase happens.
    if(entry.id.startsWith(QLatin1String("store:"))) {
        QStringList rows;
        if(!entry.detail.isEmpty() && entry.detail!=QObject::tr("Open in Steam"))rows<<QObject::tr("Price: %1").arg(entry.detail);
        if(storeItemsById_.contains(entry.value)) {
            const auto& item=storeItemsById_.value(entry.value);
            if(item.discounted && item.discountPercent>0)
                rows<<QObject::tr("Discount: -%1%").arg(item.discountPercent);
            rows<<QObject::tr("Platform: %1").arg(item.windows?QObject::tr("Windows"):assets_.text("explore_plugin_full","msg_others",QObject::tr("Other")));
        }
        rows<<QObject::tr("Steam App ID: %1").arg(entry.value);
        rows<<QObject::tr("Store: Steam");
        rows<<QString();
        rows<<QObject::tr("Selecting this title opens its store details page.");
        showMessage(entry.title,rows.join(QLatin1Char('\n')),MessageKind::Info);
        qInfo().noquote()<<"shell: options information title="<<entry.title<<"(steam store)";
        return;
    }
    // A non-Steam shortcut (steam_shortcuts.h): what the shortcut file says, never counted with the owned games.
    if(entry.id.startsWith(QLatin1String("steam-shortcut:"))) {
        const SteamShortcut* shortcut=steamShortcutByGameId(steamShortcuts_,entry.value);
        QStringList rows;
        rows<<row("msg_format","Format",QObject::tr("Non-Steam Game"));
        rows<<QObject::tr("Source: Non-Steam (a shortcut added to Steam)");
        if(shortcut) {
            QString lastPlayedStr=QObject::tr("Never");
            if(shortcut->lastPlayTime>0) {
                const QDateTime dt=QDateTime::fromSecsSinceEpoch(shortcut->lastPlayTime);
                if(dt.isValid())lastPlayedStr=dt.toString("yyyy/MM/dd HH:mm");
            }
            rows<<QObject::tr("Last Played: %1").arg(lastPlayedStr);
            if(!shortcut->tags.isEmpty())rows<<QObject::tr("Tags: %1").arg(shortcut->tags.join(QStringLiteral(", ")));
            if(!shortcut->launchOptions.isEmpty())rows<<QObject::tr("Launch Options: %1").arg(shortcut->launchOptions);
            if(!shortcut->exePath().isEmpty())rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(shortcut->exePath());
            if(!shortcut->startDir.isEmpty())rows<<QObject::tr("Start In: %1").arg(QDir::toNativeSeparators(shortcut->startDir.trimmed().remove(QLatin1Char('"'))));
            rows<<QObject::tr("Shortcut ID: %1").arg(shortcut->appId);
        }
        rows<<QString();
        rows<<QObject::tr("Starting this title asks Steam to run the shortcut.");
        showMessage(entry.title,rows.join('\n'),MessageKind::Info);
        qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size()<<"(non-steam shortcut)";
        return;
    }
    bool numericSteam=false;entry.value.toULongLong(&numericSteam);
    if(entry.id.startsWith(QLatin1String("steam:")) || (numericSteam && (entry.action==Action::LaunchSteam || entry.action==Action::InstallSteam))) {
        const QString appId=entry.value;
        const SteamGame* installed=nullptr;
        for(const auto& g:steamInstalled_.games)if(g.appId==appId){installed=&g;break;}
        const OwnedGame* owned=nullptr;
        for(const auto& g:ownedGames_)if(g.appId==appId){owned=&g;break;}
        const SteamActivity act=steamActivity_.value(appId);
        const int totalMinutes=std::max(act.playtimeMinutes,owned?owned->playtimeMinutes:0);
        QString playtimeStr=QObject::tr("Not played yet");
        if(totalMinutes>=60) {
            const int h=totalMinutes/60,m=totalMinutes%60;
            playtimeStr=m>0?QObject::tr("%1 h %2 min").arg(h).arg(m):QObject::tr("%1 h").arg(h);
        } else if(totalMinutes>0) {
            playtimeStr=QObject::tr("%1 min").arg(totalMinutes);
        }
        QString lastPlayedStr=QObject::tr("Never");
        if(act.lastPlayed>0) {
            const QDateTime dt=QDateTime::fromSecsSinceEpoch(act.lastPlayed);
            if(dt.isValid())lastPlayedStr=dt.toString("yyyy/MM/dd HH:mm");
        }
        QStringList rows;
        rows<<row("msg_format","Format",installed?QObject::tr("Steam Game (Installed)")
            :QObject::tr("Steam Game (Not Installed)"));
        rows<<row("msg_size","Size",(installed && installed->sizeOnDisk>0)?downloadSize(installed->sizeOnDisk)
            :(installed?unknown:QObject::tr("Not installed")));
        rows<<QObject::tr("Play Time: %1").arg(playtimeStr);
        rows<<QObject::tr("Last Played: %1").arg(lastPlayedStr);
        if(installed && installed->lastUpdated>0) {
            const QDateTime up=QDateTime::fromSecsSinceEpoch(installed->lastUpdated);
            if(up.isValid())rows<<row("msg_updated_date","Updated",up.toString("yyyy/MM/dd HH:mm"));
        }
        const QString colLabel=collectionLabel(appId);
        if(!colLabel.isEmpty())rows<<QObject::tr("Collections: %1").arg(colLabel);
        const QString launchArgs=steamOverlay_.launchOptions.value(appId).trimmed();
        if(!launchArgs.isEmpty())rows<<QObject::tr("Launch Options: %1").arg(launchArgs);
        if(installed && !installed->buildId.isEmpty())rows<<QObject::tr("Build ID: %1").arg(installed->buildId);
        {
            // Only a title with something going on says so: an update to run, or a transfer in Steam's queue.
            const SteamTitleView view=steamTitleView(appId);
            if(!view.detail.isEmpty() && (view.state==SteamTitleState::UpdateAvailable || view.state==SteamTitleState::Updating ||
                                          view.state==SteamTitleState::Installing || view.state==SteamTitleState::Queued))
                rows<<QObject::tr("Status: %1").arg(view.detail);
        }
        rows<<QObject::tr("Steam App ID: %1").arg(appId);
        if(installed && !installed->installDirectory.isEmpty())
            rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(installed->installDirectory);
        showMessage(entry.title,rows.join('\n'),MessageKind::Info);
        qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size()<<"(steam game)";
        return;
    }
    if(entry.id.startsWith(QLatin1String("custom:")) && entry.action==Action::LaunchApp) {
        const auto app=std::find_if(contentApps_.cbegin(),contentApps_.cend(),[&](const auto& a){return a.id==entry.value;});
        if(app!=contentApps_.cend()) {
            const QFileInfo exeInfo(app->executable);
            QStringList rows;
            rows<<row("msg_format","Format",QObject::tr("Imported Game"));
            rows<<row("msg_size","Size",exeInfo.isFile()?downloadSize(exeInfo.size()):unknown);
            rows<<row("msg_created_date_time","Created",exeInfo.isFile()?exeInfo.lastModified().toString("yyyy/MM/dd HH:mm"):unknown);
            const QString colLabel=collectionLabel(entry.id);
            if(!colLabel.isEmpty())rows<<QObject::tr("Collections: %1").arg(colLabel);
            const QString extraArgs=steamOverlay_.launchOptions.value(entry.id).trimmed();
            const QString allArgs=(app->arguments.join(' ')+QLatin1Char(' ')+extraArgs).trimmed();
            if(!allArgs.isEmpty())rows<<QObject::tr("Launch Options: %1").arg(allArgs);
            rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(app->executable);
            showMessage(entry.title,rows.join('\n'),MessageKind::Info);
            qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size()<<"(imported game)";
            return;
        }
    }
    QStringList rows;
    rows<<row("msg_format","Format",entryKind(entry));
    // A file's own facts come from the filesystem, which is the same source the console reads a Size and
    // a Created from. Anything this build cannot know stays Unknown rather than being left out, which is
    // what the firmware's own msg_info_unknown is for.
    const QFileInfo file(entry.value);
    const bool onDisk=entry.action==Action::File && !entry.value.isEmpty() && file.isFile();
    rows<<row("msg_size","Size",onDisk?downloadSize(file.size()):unknown);
    rows<<row("msg_created_date_time","Created",onDisk?file.lastModified().toString("yyyy/MM/dd HH:mm"):unknown);
    if(entry.action==Action::File) {
        // Resolution belongs to the media the console reads it from. A still image's size is in its header,
        // so it is read without decoding the picture; a video's is not available to this build.
        QString resolution=unknown;
        if(categories_[category_].id=="photo") {
            QImageReader reader(entry.value);
            if(reader.canRead()){const auto size=reader.size();if(size.isValid())resolution=QStringLiteral("%1 x %2").arg(size.width()).arg(size.height());}
        }
        rows<<row("msg_resolution","Resolution",resolution);
    }
    if(!entry.detail.isEmpty() && !onDisk)rows<<row("msg_info_detail","Details",entry.detail);   // a file on disk already shows its size and date above
    if(entry.action==Action::Folder || entry.action==Action::File || entry.action==Action::Library)
        rows<<QStringLiteral("Path: ")+QDir::toNativeSeparators(entry.value);
    // Title, blank line, then "Key: value" rows: the information page's own shape.
    showMessage(entry.title,rows.join('\n'),MessageKind::Info);
    qInfo().noquote()<<"shell: options information title="<<entry.title<<"rows="<<rows.size();
}
QStringList Shell::optionsStructure() const {
    // The panel's own shape as data, in build order: a row's title plus the flags it carries, so a scripted run
    // can assert the two groups and the two chevron/badge rows without reading the drawing code.
    QStringList lines;
    for(const auto& option:options_) {
        QString flags;
        if(option.dividerBefore)flags+=QLatin1Char('B');   // the group break starts on this row
        if(option.submenu)flags+=QLatin1Char('>');
        if(option.gateBadge)flags+=QLatin1Char('G');
        if(!option.enabled)flags+=QLatin1Char('X');
        lines<<option.title+(flags.isEmpty()?QString():QStringLiteral("[")+flags+QLatin1Char(']'));
    }
    return lines;
}
void Shell::buildGroupContentMenu() {
    // The frame's level (frames/menu-submenu-group-content.png) lists the group keys with All last and focuses
    // the current choice. The keys a list can offer depend on the list: that console's game list offered By
    // Format and By Album because its rows carry a media format. This build's rows carry a title and nothing
    // else, so the one key it can compute is the first letter - and All, which makes the grouping reversible.
    // The seven other keys the firmware's table carries (msg_album_folder, msg_artist_folder, msg_genre_folder,
    // msg_format_folder, msg_month_folder, msg_year_folder, msg_track_folder, msg_sale_year_folder) would group
    // nothing here, so they are not listed: a label that groups nothing is worse than its absence (F3/H3).
    int parentGroups=options_.isEmpty()?0:1;
    for(const auto& row:options_)if(row.dividerBefore)++parentGroups;
    optionsParent_=options_;optionsNested_=true;optionsTitle_=optionLabel({"msg_folder_class","Group Content"});
    options_.clear();
    const bool grouped=!pages_.isEmpty()&&pages_.last().grouped;
    const QString groupKey=pages_.isEmpty()?QString{}:pages_.last().groupKey;
    bool hasGameRows=false;
    if(!pages_.isEmpty()) {
        const auto& src=pages_.last().grouped?pages_.last().groupedSource:pages_.last().entries;
        for(const auto& r:src)if(r.id.startsWith(QLatin1String("steam:")) || r.id.startsWith(QLatin1String("custom:"))){hasGameRows=true;break;}
    }
    addOption({"msg_title_folder","By Title"},OptionCommand::GroupByTitle,"group-title");
    options_.last().active=grouped && (groupKey.isEmpty() || groupKey==QLatin1String("title"));
    if(hasGameRows && !qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        addOption({"","By Collection"},OptionCommand::GroupByCollection,"group-collection");
        options_.last().active=grouped && groupKey==QLatin1String("collection");
        addOption({"","By Status"},OptionCommand::GroupByStatus,"group-status");
        options_.last().active=grouped && groupKey==QLatin1String("status");
    }
    addOption({"msg_all","All"},OptionCommand::GroupAll,"group-all");
    options_.last().active=!grouped;
    optionsSelection_=0;
    for(int i=0;i<options_.size();++i)if(options_[i].active){optionsSelection_=i;break;}
    interactionAudio_.play(InteractionAudio::Cue::Options);
    QStringList titles;for(const auto& row:options_)titles<<row.title;
    qInfo().noquote()<<"shell: options group menu opened rows="<<options_.size()
        <<"labels="<<titles.join('|')<<"groups=1 parentGroups="<<parentGroups
        <<"current="<<(grouped?QStringLiteral("by-title"):QStringLiteral("all"))
        <<"unlisted=msg_album_folder,msg_artist_folder,msg_genre_folder,msg_format_folder,msg_month_folder,"
          "msg_year_folder,msg_track_folder,msg_sale_year_folder(no row on these pages carries the key)";
    if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        QJsonArray rows;
        for(const auto& row:options_)rows.push_back(QJsonObject{{"title",row.title},{"key",row.labelKey},
            {"command",int(row.command)},{"active",row.active}});
        QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".group.json");
        if(file.open(QIODevice::WriteOnly))
            file.write(QJsonDocument(QJsonObject{{"page",pages_.isEmpty()?QString{}:pages_.last().title},
                {"rows",rows},{"grouped",grouped},
                {"unlisted","msg_album_folder,msg_artist_folder,msg_genre_folder,msg_format_folder,"
                            "msg_month_folder,msg_year_folder,msg_track_folder,msg_sale_year_folder"}}).toJson());
    }
}
void Shell::groupPageBy(OptionCommand command) {
    if(pages_.isEmpty())return;
    auto& page=pages_.last();
    if(command==OptionCommand::GroupAll) {
        if(!page.grouped)return;
        const int count=page.groupedSource.size();
        page.entries=page.groupedSource;page.groupedSource.clear();page.grouped=false;page.groupKey.clear();
        page.selection=0;
        qInfo().noquote()<<QStringLiteral("shell: group content restored page=\"%1\" rows=%2")
            .arg(page.title).arg(count);
        return;
    }
    // By Title / By Collection / By Status. The ungrouped rows are kept on the page, so All puts them back
    // without a rescan and a group folder can be opened from them.
    if(!page.grouped)page.groupedSource=page.entries;
    QMap<QString,QVector<Entry>> groups;
    if(command==OptionCommand::GroupByCollection) {
        page.groupKey=QStringLiteral("collection");
        for(const auto& row:page.groupedSource) {
            const QString appKey=row.id.startsWith(QLatin1String("steam:"))?row.value:row.id;
            bool matched=false;
            for(const auto& col:collections_)if(col.appIds.contains(appKey)){groups[col.name].push_back(row);matched=true;}
            if(!matched)groups[QObject::tr("Uncategorized")].push_back(row);
        }
    } else if(command==OptionCommand::GroupByStatus) {
        page.groupKey=QStringLiteral("status");
        for(const auto& row:page.groupedSource) {
            QString bucket;
            if(row.action==Action::LaunchSteam || row.action==Action::LaunchApp || row.action==Action::Launch)
                bucket=QObject::tr("Installed");
            else bucket=QObject::tr("Not Installed");
            groups[bucket].push_back(row);
        }
    } else {
        page.groupKey=QStringLiteral("title");
        for(const auto& row:page.groupedSource)groups[groupLetter(row.title)].push_back(row);
    }
    page.entries.clear();
    for(auto it=groups.cbegin();it!=groups.cend();++it) {
        auto folder=item(QStringLiteral("group:")+it.key(),it.key(),QStringLiteral("item_tex_plain_folder"),
            QStringLiteral("explore_plugin_full"),Action::GroupFolder,it.key());
        folder.detail=(it.value().size()==1?QObject::tr("1 item"):QObject::tr("%1 items").arg(it.value().size()));
        folder.source=QStringLiteral("native");
        page.entries.push_back(std::move(folder));
    }
    page.grouped=true;page.selection=0;
    qInfo().noquote()<<QStringLiteral("shell: group content by %5 page=\"%1\" rows=%2 groups=%3 keys=%4")
        .arg(page.title).arg(page.groupedSource.size()).arg(page.entries.size())
        .arg([&groups]{QStringList keys;for(auto it=groups.cbegin();it!=groups.cend();++it)keys<<it.key();
            return keys.join(QChar(','));}(),page.groupKey);
}
void Shell::openGroupFolder(const Entry& entry) {
    // A group folder is a page of the rows that share one key: the same entries, in the same order, so a row's
    // action, value and information page are unchanged. Circle returns to the letter list, whose All puts the
    // page back together.
    if(pages_.isEmpty() || !pages_.last().grouped)return;
    const QString mode=pages_.last().groupKey;
    Page page;page.title=entry.value;
    for(const auto& row:pages_.last().groupedSource) {
        if(mode==QLatin1String("collection")) {
            const QString appKey=row.id.startsWith(QLatin1String("steam:"))?row.value:row.id;
            bool inThis=false,inAny=false;
            for(const auto& col:collections_)if(col.appIds.contains(appKey)) {
                inAny=true;
                if(col.name==entry.value)inThis=true;
            }
            if(inThis || (!inAny && entry.value==QObject::tr("Uncategorized")))page.entries.push_back(row);
        } else if(mode==QLatin1String("status")) {
            QString bucket;
            if(row.action==Action::LaunchSteam || row.action==Action::LaunchApp || row.action==Action::Launch)
                bucket=QObject::tr("Installed");
            else bucket=QObject::tr("Not Installed");
            if(bucket==entry.value)page.entries.push_back(row);
        } else if(groupLetter(row.title)==entry.value) {
            page.entries.push_back(row);
        }
    }
    if(page.entries.isEmpty())return;
    pages_.push_back(std::move(page));
    qInfo().noquote()<<QStringLiteral("shell: group folder opened key=%1 rows=%2")
        .arg(entry.value).arg(int(pages_.last().entries.size()));
}
void Shell::sortPageByDate(bool ascending,bool created) {
    auto& page=pages_.last();
    if(page.entries.size()<2)return;
    const QString selected=page.entries.value(page.selection).id;
    const auto first=page.libraryRoot?page.entries.begin()+1:page.entries.begin();   // Choose Media Folder stays first
    // The firmware's own sort fields are dates (A3: Creation Date / Update Date / Import Date / Release Year /
    // Film Date / Earned Date). A local row carries the two dates this build can read from the file system;
    // a row with no readable time sorts after the ones that have one rather than being given an invented date.
    const auto stamp=[created](const Entry& entry){
        const QFileInfo info(entry.value);
        const QDateTime when=created?info.birthTime():info.lastModified();
        return when.isValid()?when:info.lastModified();
    };
    std::stable_sort(first,page.entries.end(),[&stamp,ascending](const Entry& left,const Entry& right){
        const QDateTime l=stamp(left),r=stamp(right);
        const bool leftKnown=l.isValid(),rightKnown=r.isValid();
        if(leftKnown!=rightKnown)return leftKnown;
        if(!leftKnown)return false;
        return ascending?l<r:l>r;
    });
    for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==selected){page.selection=i;break;}
    qInfo().noquote()<<"shell: options sorted page"<<page.title<<(created?"creation date":"update date")
        <<(ascending?"ascending":"descending")<<page.entries.size()<<"rows";
}
// Leaves the player surface (Circle, or a video that ran to the end of its queue): remembers or forgets the resume point and
// puts every piece of playback state back, so nothing of a half-closed player is left behind.
void Shell::closeMediaPlayback() {
    // Leaving playback remembers where it was, so reopening resumes there. Ten seconds in and
    // fifteen from the end are not worth remembering on long media; short clips use a tenth.
    const qint64 at=player_->position(),total=player_->duration();
    bool worth=total>0 && at>std::max<qint64>(10000,total/20) && at<total-std::max<qint64>(15000,total/20);
    if(!worth && total>0 && total<=60000)worth=at>total/10 && at<total*9/10;
    if(!resumePath_.isEmpty() && worth)storeResumePosition(resumePath_,at,total,mediaTitle_);
    else clearResumePosition(resumePath_);
    resumePath_.clear();resumePending_=0;mediaDisplayPinned_=false;
    ++photoRequest_;++mediaRequest_;jellyfinRequest_=0;finishJellyfinPlayback();jellyfinQueue_=false;mediaOpen_=false;galleryPaths_.clear();mediaQueue_.clear();mediaFailures_=0;slideshow_.stop();photo_={};player_->stop();player_->setSource({});loading_=false;status_.clear();emit mediaFrame({});
    cancelNextOffer();nextLookup_=0;mediaSpeed_=1.0;player_->setPlaybackRate(1.0);embeddedSubtitleText_.clear();
    // Nothing is playing, so no subtitle file or audio track is current. The per-file choice stays in
    // subtitleChoice_, which is what makes reopening the same file come back on the same track.
    subtitleTracks_.clear();subtitleTrackIndex_=-1;subtitleCueNumber_=0;subtitleMediaPath_.clear();++subtitleGeneration_;
    audioTracks_.clear();audioRejected_.clear();activeAudioTrack_=-1;mediaChapters_.clear();
}
void Shell::back() {
    if(setupCaptureInput(QStringLiteral("Circle / Esc")))return;   // D8 pad test
    touch();
    // The busy page blocks list actions (DIALOGS-FIRMWARE 2.8; FIDELITY-BEHAVIOUR N10), and Circle is a list
    // action: the console has no way out of page_busy and neither does this. The one exception is kept below -
    // a message page is dismissed first, so a result page is never trapped behind a busy flag.
    if(busy_ && message_.isEmpty()) {
        // A pad-only owner must never be stuck behind a wait that does not end: past kBusyEscapeMs Circle abandons it
        // (the late result is dropped by the generation / token checks) and leaves the page it started from.
        // Only a wait with no progress bar: a copy that reports progress is working, not stalled.
        if(busyProgress_<0. && padonly::busyEscapeDue(busy_,!message_.isEmpty(),busyClock_.isValid(),busyClock_.isValid()?busyClock_.elapsed():0)) {
            qInfo().noquote()<<"busy: Circle abandoned a wait that ran past"<<padonly::kBusyEscapeMs<<"ms";
            ++hydraPageGeneration_;
            if(settingsWrite_.stage==WriteStage::Proceed)cancelSettingWrite(QStringLiteral("Circle on a stalled busy page"));
            busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
            interactionAudio_.play(InteractionAudio::Cue::Back);
            emit changed();
            return;
        }
        qInfo().noquote()<<"busy: navigation refused (Circle) while the busy page is up";
        return;
    }
    if(!message_.isEmpty() || mediaOpen_ || !pages_.isEmpty())interactionAudio_.play(InteractionAudio::Cue::Back);
    // Circle dismisses any surface; on a box it is the cancel button, so the accepted action is dropped
    // with the message (clearMessage forgets it). snd_cancel (Cue::Back) is the obvious cancel cue but is
    // UNPROVEN for a dialog - nothing local ties it to one.
    if(!message_.isEmpty()) {
        // The cancel path never consults the answer: No, Yes or no answer row, Circle closes without the
        // action and snd_cancel plays above. The log names the focus the box had when it was cancelled.
        if(dialogLog_ && messageKind_==MessageKind::Box)
            qInfo().noquote()<<"dialog: box cancel choice="
                <<(messageBoxChoices_?(messageBoxChoice_==BoxChoice::Yes?"yes":"no"):"none");
        if(settingsWrite_.stage==WriteStage::Ask)cancelSettingWrite(QStringLiteral("Circle on the ask page"));
        if(steamPrompt_)steamSwitchCancel(QStringLiteral("Circle on the prompt"));
        clearMessage();
        if(settingsWrite_.stage==WriteStage::FinishOk || settingsWrite_.stage==WriteStage::FinishFailed)finishSettingWrite();
    }
    // Circle on the Play Next Episode countdown cancels it and stays on the finished episode.
    else if(mediaOpen_ && nextOffer_.active){cancelNextOffer();status_=tr("Next episode cancelled");emit changed();}
    else if(mediaOpen_)closeMediaPlayback();
    // Circle on a sign-in page is the page's Cancel row: it leaves the page and aborts a request still in
    // flight, so Back can never strand an authentication the user has walked away from.
    else if(setupHandleBack());   // D8: Circle on the setup Welcome page asks before leaving
    else if(!pages_.isEmpty() && pages_.last().signIn)cancelJellyfinSignInPage();
    else if(!pages_.isEmpty() && pages_.last().jfSetup)closeJellyfinSetupPage();   // abandons a check or a search in flight
    else if(steamCmdBack());   // Circle on the SteamCMD sign-in page stops SteamCMD and wipes the password
    else if(multiSelect_)exitMultiSelect();   // Circle leaves the marking mode before it leaves the page
    else if(browseUp());   // Circle in the folder browser goes up one folder; at This PC it leaves the page
    // Circle/Esc on a release job never cancels it: Back always just navigates away and leaves the
    // download running (the console's Cancel lives in the Triangle menu, not Circle). The ordinary pop
    // below covers the Download Management list and a release job's detail page.
    else if(!pages_.isEmpty()){library_.cancel();scanRequest_=0;jellyfinRequest_=0;loading_=false;status_.clear();++hydraPageGeneration_;++rawgDetailRequest_;pages_.removeLast();
        if(!pages_.isEmpty() && !pages_.last().seerr.isEmpty())refreshSeerrPage();}
    emit changed();
}
void Shell::chooseLibrary(const QString& folder) {
    if(folder.isEmpty())return;
    if(preferences_.setValue("library/"+categories_[category_].id,folder)){openDirectory(folder,true);emit changed();}
}
void Shell::openDirectory(const QString& path,bool libraryRoot) {
    if(pages_.size()>=32){showMessage("The maximum folder depth has been reached.",MessageKind::Page);return;}
    Page page;page.title=QFileInfo(path).fileName();page.directory=path;page.libraryRoot=libraryRoot;
    const QString kind=categories_[category_].id;
    pages_.push_back(std::move(page));
    loading_=true;status_=QObject::tr("Reading media folder...");
    scanRequest_=library_.scan(path,kind=="photo"?MediaKind::Photo:kind=="music"?MediaKind::Music:MediaKind::Video);
    // The busy page is a state, not a status line (FIDELITY-BEHAVIOUR N12/X5): from here until the scan's
    // rows land, busy() is true, navigation is refused (N10/N11) and View draws page_busy.
    qInfo().noquote()<<QStringLiteral("busy: page_busy raised (list scan) page=\"%1\" request=%2")
        .arg(QDir::toNativeSeparators(path)).arg(scanRequest_);
}
void Shell::openFile(const Entry& entry) {
    jellyfinQueue_=false;
    if(categories_[category_].id=="photo") {
        const auto request=++photoRequest_;loading_=true;photoRotation_=0;photo_={};photoPath_=entry.value;emit mediaFrame({});
        auto* watcher=new QFutureWatcher<QImage>(this);
        connect(watcher,&QFutureWatcher<QImage>::finished,this,[this,watcher,request]{
            watcher->deleteLater();if(request!=photoRequest_ || !mediaOpen_)return;
            loading_=false;photo_=watcher->result();
            if(photo_.isNull()){slideshow_.stop();mediaOpen_=false;showMessage(assets_.text("photoviewer_plugin","msg_error_display",QObject::tr("The image cannot be displayed.")),MessageKind::Page);}else showPhoto();
            emit changed();
        });
        watcher->setFuture(QtConcurrent::run([path=entry.value]{
            QImageReader reader(path);reader.setAutoTransform(true);const auto size=reader.size();
            if(!size.isValid() || size.width()>65536 || size.height()>65536)return QImage{};
            if(size.width()>3840 || size.height()>2160)reader.setScaledSize(size.scaled(3840,2160,Qt::KeepAspectRatio));
            return reader.read();
        }));
    } else {
        QVector<PlaybackQueue::Item> queue;int selected=-1;
        for(const auto& file:entries())if(file.action==Action::File) {
            if(file.id==entry.id)selected=int(queue.size());
            queue.push_back({file.value,file.title});
        }
        if(selected<0){selected=int(queue.size());queue.push_back({entry.value,entry.title});}
        mediaQueue_.clear();mediaQueue_.setRepeat(static_cast<PlaybackQueue::Repeat>(mediaRepeatMode()));
        mediaQueue_.setShuffle(preferences_.value("media/shuffle").toBool());mediaQueue_.reset(std::move(queue),selected);
        mediaFailures_=0;startQueuedMedia();return;
    }
    mediaOpen_=true;mediaTitle_=entry.title;
}
int Shell::mediaRepeatMode() const {
    // Preserve the earlier Repeat-current preference until the user chooses a new mode.
    if(!preferences_.contains("media/repeatMode") && preferences_.value("media/repeat").toBool())return 1;
    return preferences_.value("media/repeatMode").toInt();
}
qint64 Shell::resumePositionFor(const QString& path) const {
    if(path.isEmpty())return 0;
    // Both shapes answer: a migrated record and a legacy bare number resume identically.
    return resumeMilliseconds(resumeMap(preferences_.value("media/resume").toString()).value(resumeIdFor(path)));
}
void Shell::storeResumePosition(const QString& path,qint64 positionMs,qint64 durationMs,const QString& title) {
    if(path.isEmpty()||positionMs<=0)return;
    auto map=resumeMap(preferences_.value("media/resume").toString());
    const QString id=resumeIdFor(path);
    map.insert(id,resumeRecord(path,positionMs,durationMs,title,resumeSecondsNow()));
    QStringList evicted;boundResumeMap(map,&evicted);
    for(const auto& lost:evicted)qWarning().noquote()<<"continue: dropped resume point"<<lost<<"(the map is capped at 64)";
    preferences_.setValue("media/resume",resumeJson(map));
    qInfo().noquote()<<QString("continue: stored %1 ms%2 for %3")
        .arg(positionMs).arg(durationMs>0?QString(" of %1 ms").arg(durationMs):QString{})
        .arg(title.isEmpty()?QFileInfo(path).fileName():title);
}
void Shell::clearResumePosition(const QString& path) {
    if(path.isEmpty())return;
    auto map=resumeMap(preferences_.value("media/resume").toString());
    const QString id=resumeIdFor(path);
    if(!map.contains(id))return;
    map.remove(id);
    preferences_.setValue("media/resume",resumeJson(map));
    qInfo().noquote()<<QString("continue: cleared the resume point for %1; %2 still remembered")
        .arg(QFileInfo(path).fileName()).arg(map.size());
}
// Migration, run once at load (the Shell constructor). The old map held {id: milliseconds} with no path,
// so nothing could be listed: each such entry is re-keyed as a record with no path (marked pathless),
// resolved against the configured media libraries by hashing their playable files, and dropped with a
// logged reason when no file matches. A data directory that is already in the new shape is not rewritten.
void Shell::migrateResumePoints() {
    const QString key="media/resume";
    const auto raw=preferences_.value(key).toString();
    if(raw.trimmed().isEmpty())return;
    const auto map=resumeMap(raw);
    if(map.isEmpty())return;
    QJsonObject next;QSet<QString> pathless;QStringList unreadable;int legacy=0;
    for(auto it=map.begin();it!=map.end();++it) {
        QJsonObject record;
        if(it.value().isObject())record=it.value().toObject();
        else if(it.value().isDouble() && std::isfinite(it.value().toDouble()) &&
                it.value().toDouble()>=0.0 && it.value().toDouble()<=86400000.0) {
            // The old shape. It carries no path, no title and no time; the time it is given is the
            // migration time, because an invented earlier one would be a history this build does not have.
            record=resumeRecord({},qint64(it.value().toDouble()),0,{},resumeSecondsNow());
            ++legacy;
        } else { unreadable<<it.key();continue; }   // neither shape this build accepts
        if(record.value("path").toString().isEmpty())pathless.insert(it.key());
        next.insert(it.key(),record);
    }
    for(const auto& id:unreadable)
        qWarning().noquote()<<"continue: dropped resume point"<<id
            <<":the value is neither a record nor a 0-24 h millisecond count";
    if(pathless.isEmpty() && unreadable.isEmpty())return;   // nothing to migrate: leave the stored bytes alone
    // The roots to resolve against: the same three media libraries the columns read. Nothing else on disk
    // is touched, and a folder that is not configured is not guessed at.
    QStringList roots;QSet<QString> seen;
    for(const QString& name:{"library/video","library/music","library/photo"}) {
        const auto path=preferences_.value(name).toString().trimmed();
        if(path.isEmpty())continue;
        const QFileInfo info(path);
        QString root=info.canonicalFilePath();
        if(root.isEmpty())root=QDir::cleanPath(QDir::fromNativeSeparators(info.absoluteFilePath()));
        if(root.isEmpty() || !QFileInfo(root).isDir() || seen.contains(root))continue;
        seen.insert(root);roots<<root;
    }
    QHash<QString,QString> resolved;int scanned=0;bool capped=false;
    if(!pathless.isEmpty() && !roots.isEmpty()) {
        QElapsedTimer timer;timer.start();
        resolved=resolveResumePaths(pathless,roots,scanned,capped);
        qInfo().noquote()<<QString("continue: resolving %1 pathless resume point(s) against %2 media library folder(s); %3 file(s) hashed in %4 ms%5")
            .arg(pathless.size()).arg(roots.size()).arg(scanned).arg(timer.elapsed())
            .arg(capped?QString(", stopped at the 5000-file cap"):QString{});
    }
    int kept=0,dropped=0;
    for(const auto& id:pathless) {
        const auto record=next.value(id).toObject();
        const qint64 ms=qint64(record.value("ms").toDouble(0));
        if(resolved.contains(id)) {
            auto filled=record;
            const QString path=resolved.value(id);
            filled.insert("path",path);
            if(filled.value("title").toString().isEmpty())filled.insert("title",QFileInfo(path).completeBaseName());
            next.insert(id,filled);++kept;
            qInfo().noquote()<<"continue: migrated pathless resume point"<<id<<"("+QString::number(ms)+" ms) ->"
                <<QDir::toNativeSeparators(path);
        } else {
            next.remove(id);++dropped;
            const QString reason=roots.isEmpty()
                ?QStringLiteral("no media library is configured, so the file behind this id could not be found")
                :QStringLiteral("%1 file(s) under %2 configured media library folder(s) were hashed and none matched%3")
                    .arg(scanned).arg(roots.size())
                    .arg(capped?QStringLiteral(", and the scan stopped at its 5000-file cap"):QString{});
            qWarning().noquote()<<"continue: dropped pathless resume point"<<id<<"("+QString::number(ms)+" ms):"<<reason;
        }
    }
    QStringList evicted;boundResumeMap(next,&evicted);
    for(const auto& lost:evicted)qWarning().noquote()<<"continue: dropped resume point"<<lost<<"(the map is capped at 64)";
    if(next==map)return;
    if(!preferences_.setValue(key,resumeJson(next)))
        qWarning().noquote()<<"continue: the migrated resume points could not be written:"<<preferences_.error();
    else
        qInfo().noquote()<<QString("continue: resume points migrated - %1 resolved, %2 dropped, %3 remembered%4")
            .arg(kept).arg(dropped).arg(next.size())
            .arg(legacy?QString(" (%1 of them came from the old format)").arg(legacy):QString{});
}
// ---- The per-title audio and subtitle choice (preference media/choices, jellyfin_player.h) ----------------------
// A Jellyfin title is keyed by its item id, a local file by the same truncated path hash the resume points use.
// Jellyfin stores server stream indexes; a local file stores the player's track ordinals. -2 = nothing remembered.
QString Shell::choiceKey() const {
    if(jellyfinQueue_)return jellyfinPlayback_.itemId.isEmpty()?QString{}:QStringLiteral("jf")+jellyfinPlayback_.itemId;
    if(subtitleMediaPath_.isEmpty() || subtitleMediaPath_.startsWith(QLatin1String("jellyfin:")))return {};
    return resumeIdFor(subtitleMediaPath_);
}
jfplayer::Choice Shell::recallChoice() const {
    const QString key=choiceKey();
    if(key.isEmpty())return {};
    return jfplayer::choiceFor(QJsonDocument::fromJson(preferences_.value("media/choices").toString().toUtf8()).object(),key);
}
void Shell::rememberChoice(int audio,int subtitle) {
    const QString key=choiceKey();
    if(key.isEmpty())return;
    const auto map=jfplayer::withChoice(QJsonDocument::fromJson(preferences_.value("media/choices").toString().toUtf8()).object(),
        key,audio,subtitle,QDateTime::currentSecsSinceEpoch());
    preferences_.setValue("media/choices",QString::fromUtf8(QJsonDocument(map).toJson(QJsonDocument::Compact)));
}
void Shell::noteAudioChoice(int ordinal) {
    if(!jellyfinQueue_){rememberChoice(ordinal,-2);return;}
    int n=0;
    for(const auto& stream:jellyfinPlayback_.streams) {
        if(stream.type!="Audio")continue;
        if(n++==ordinal){rememberChoice(stream.index,-2);return;}
    }
}
void Shell::noteSubtitleChoice(int index) {
    if(!jellyfinQueue_){rememberChoice(-2,index<0?-1:index);return;}
    if(index<0 || index>=subtitleTracks_.size()){rememberChoice(-2,-1);return;}
    bool ok=false;
    const int stream=subtitleTracks_[index].path.section('#',-1).toInt(&ok);
    if(ok)rememberChoice(-2,stream);
}
int Shell::rememberedResumeCount() const {
    int count=0;
    for(const auto& point:resumePoints(resumeMap(preferences_.value("media/resume").toString())))
        if(!point.path.isEmpty())++count;
    return count;
}
// The page itself: newest first, at most 20 rows, nothing older than 30 days. An age-hidden entry is
// only hidden - the stored map keeps its own 64-entry bound, so replaying the title refreshes it rather
// than this page quietly deleting a position the user may still want.
QVector<Entry> Shell::continueWatchingRows() const {
    const auto points=resumePoints(resumeMap(preferences_.value("media/resume").toString()));
    const qint64 now=resumeSecondsNow();
    QVector<Entry> rows;int old=0,over=0,missing=0;
    for(const auto& point:points) {
        if(point.path.isEmpty())continue;
        if(point.at>0 && now-point.at>kContinueMaxAgeSeconds){++old;continue;}
        if(rows.size()>=kContinueRowLimit){++over;continue;}
        const bool present=QFileInfo::exists(point.path);
        const QString title=point.title.isEmpty()?QFileInfo(point.path).completeBaseName():point.title;
        auto row=item("continue:"+point.id,title,"video_tex_album_default","explore_plugin_full",
            present?Action::File:Action::Unavailable,point.path);
        row.disabled=!present;
        if(!present) {
            ++missing;
            // The reason is the row's own line, so it is visible on the couch without opening anything;
            // Triangle still offers Remove, which is the only thing a row with no file can do.
            row.detail=QObject::tr("Missing - this file is not on disk any more. Triangle removes it.");
        } else {
            const QString at=MediaControls::formatTime(point.ms);
            row.detail=point.dur>point.ms
                ?QObject::tr("Resuming at %1 of %2 (%3 left)").arg(at,MediaControls::formatTime(point.dur),
                                                                  MediaControls::formatTime(point.dur-point.ms))
                :QObject::tr("Resuming at %1").arg(at);
        }
        rows.push_back(std::move(row));
    }
    if(old||over||missing)
        qInfo().noquote()<<QString("continue watching: %1 row(s) listed; %2 older than 30 days, %3 past the %4-row cap, %5 missing on disk")
            .arg(rows.size()).arg(old).arg(over).arg(kContinueRowLimit).arg(missing);
    return rows;
}
void Shell::openContinueWatching() {
    if(pages_.size()>=32){showMessage(QObject::tr("The maximum folder depth has been reached."),MessageKind::Page);return;}
    auto rows=continueWatchingRows();
    const QString title=QObject::tr("Continue Watching");
    if(rows.isEmpty()) {
        qInfo().noquote()<<"continue watching: nothing to continue";
        // The firmware's empty-list line, drawn as a list row rather than as a dialog (D3).
        showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
        emit changed();
        return;
    }
    qInfo().noquote()<<QString("continue watching: page opened with %1 row(s)").arg(rows.size());
    Page page;page.title=title;page.entries=std::move(rows);page.continuePage=true;
    pages_.push_back(std::move(page));
}
// --- The settings write chain ----------------------------------------------------------------------
// audit/SETTINGS-FIRMWARE.md section 4 names the console's three shapes for applying a setting: a result
// page (page_*_finish), a full confirmation chain (page_*_top -> *_ask -> *_proceed -> *_finish), or nothing
// at all (the value changes on the row and the list redraws). FIDELITY-BEHAVIOUR I77 records that this build
// only ever did the third. The chain below is the second shape, run on the surfaces this app already draws -
// the two-answer Box for the ask, the page_busy state for the proceed, the page message for the result - and
// every sentence is read from sysconf_plugin (the settings plugin) where that plugin ships one. Which stages
// a row gets is a per-class decision, and each class names its evidence:
//
//   host/* writes            ask + finish. sysconf_plugin ships the settings plugin's own accept-a-setting
//                            page (msg_setting_ask_back_prev_setting, "Do you want to accept this setting?"),
//                            its save result (msg_saved, "Save completed.") and its failure
//                            (msg_error_setting, "The setting could not be completed."). A host write is the
//                            one class that leaves this app and changes the computer, and the one whose
//                            failure the user has to see.
//   app-store writes         finish only. The console's value writes were measured to commit from the band
//                            and redraw the row with no ask page: SETTINGS-FIRMWARE 4.3 ("the value changes on
//                            the row and the list redraws ... this is what most of the 16 pages do"),
//                            DIALOGS-FIRMWARE 3.6 ("a successful settings change has no dialog") and the
//                            Color chip commit (SETTINGS-FIRMWARE 16.5 write-test: the band closes and the
//                            page is back at depth 1). So they keep the one-step commit; the stage they gain
//                            is the result page, in the plugin's own words - msg_saved, or
//                            msg_set_datetime_completed ("Date and time set completed.") for the clock rows -
//                            and msg_error_setting plus the store's own error when the write is refused.
//   Restore Default Settings ask + proceed + finish. The console's own chain for this row is
//                            page_console_setting_init_top|proceed|finish with msg_setting_init_ask1/ask2,
//                            msg_initializing ("Restoring default settings...") and msg_initialized. It is
//                            the one multi-key write here, so it is the one row that gets the proceed stage.
//
// Left direct, with the reason: media/repeatMode, media/shuffle and media/repeat are the player panel's own
// cycling rows and the console changes them in place (MEDIA-PANELS-FIRMWARE 4, 11.4); photo/* is this
// build's own page with no console row; display/fullscreen is a native window mode; and Action::SelectUser
// stays a one-step session switch because that is the measured behaviour the audit scores as a match (U1:
// "shell: user switched ... volume= 20 ... to ... volume= 80"). The display-awake hold and the display-off
// request are host writes made from playback state and the idle timer, not from a row, so no row asks for
// them (S1/S2, proved in that section instead).
namespace {
constexpr int kWriteProceedMinMs=900;   // the proceed page's minimum visible time (a fit: untimed in 4.93)
// The first line of a firmware string: the console's ask-page body carries a second line ("If you do not
// press any buttons, the system will automatically go back to the previous setting.") that this build has no
// revert timer to honour, so promising it would be false. The dropped line is named in the log.
QString firstLine(const QString& text) {
    const int at=text.indexOf('\n');
    return at<0?text:text.left(at);
}
}
void Shell::beginSettingWrite(const Entry& entry) {
    ++settingsWriteToken_;
    SettingsWrite write;
    write.key=entry.setting;write.label=entry.title;write.value=entry.option;
    write.valueText=entry.title;                       // the band row's own label is the chosen item
    write.popBand=!pages_.isEmpty();                    // a band is open: the finish returns to the row list
    write.host=entry.setting.startsWith(QLatin1String("host/"));
    const auto sysconf=[this](const QString& key,const QString& fallback) {
        return assets_.text("sysconf_plugin",key,fallback);
    };
    // The result page's two sentences, and the failure body, are the settings plugin's own.
    write.okText=sysconf("msg_saved",QObject::tr("Save completed."));
    write.failText=sysconf("msg_error_setting",QObject::tr("The setting could not be completed."));
    if(write.key.startsWith(QLatin1String("clock/")))
        write.okText=sysconf("msg_set_datetime_completed",QObject::tr("Date and time set completed."));
    if(write.host) {
        // Accept-a-setting: the settings plugin's own ask body. Its second line is dropped (no revert timer).
        const QString ask=sysconf("msg_setting_ask_back_prev_setting",
            assets_.text("sysconf_plugin","msg_setting_ask_back_prev_setting",QObject::tr("Do you want to accept this setting?\nIf you do not press any buttons, the system will automatically go back to the previous setting.")));
        write.askBody=firstLine(ask);
        if(write.askBody.isEmpty())write.askBody=QObject::tr("Do you want to accept this setting?");
    }
    write.slow=false;
    write.asyncAutostart=(write.key==QLatin1String("host/startAtSignIn"));
    if(write.asyncAutostart)
        write.proceedText=firstLine(sysconf("msg_wait",QObject::tr("Please wait...")));
    // Back to the system's theme with no wallpaper of the user's own: the original background returns, so
    // the write is two keys and must stay atomic (the earlier single-frame path did the same).
    write.themeToSystem=entry.setting=="appearance/theme" && entry.option.toString().isEmpty()
        && backgroundMode()==2 && wallpaper().isEmpty();
    settingsWrite_=write;
    qInfo().noquote()<<QStringLiteral("settings: write stage=ask key=%1 row=\"%2\" value=\"%3\" ask=%4 "
        "proceed=no finish=\"%5\"+\"msg_error_setting\" source=sysconf_plugin")
        .arg(write.key,entry.title,write.valueText,
             write.askBody.isEmpty()?QStringLiteral("none"):QStringLiteral("msg_setting_ask_back_prev_setting"),
             write.okText);
    if(!settingsWrite_.askBody.isEmpty()) {
        settingsWrite_.stage=WriteStage::Ask;
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        showConfirm(assets_.text("explore_plugin_full","msg_setting",QObject::tr("Settings")),settingsWrite_.askBody,[this]{startSettingsWritePage();});
        emit changed();
        return;
    }
    startSettingsWritePage();
}
void Shell::beginResetWrite() {
    // page_console_setting_init_top -> proceed -> finish, with the strings that chain uses in sysconf_plugin:
    // msg_setting_init_ask1 ("The settings below will be restored:"), msg_setting_init_ask2 ("Are you sure you
    // want to restore settings?"), msg_initializing ("Restoring default settings...") and msg_initialized.
    // The last sentence of msg_initialized ("Press the %e button to restart.") is dropped: this reset is the
    // app's own store and needs no restart, so quoting it would instruct an action that does not exist.
    const auto sysconf=[this](const QString& key,const QString& fallback) {
        return assets_.text("sysconf_plugin",key,fallback);
    };
    ++settingsWriteToken_;
    SettingsWrite write;
    write.key=QStringLiteral("settings/restoreDefaults");
    write.label=assets_.text("sysconf_plugin","msg_init_setting",QObject::tr("Restore Default Settings"));
    write.resetAll=true;write.slow=true;write.popBand=false;
    const QString ask1=sysconf("msg_setting_init_ask1",QObject::tr("The settings below will be restored:"));
    const QString ask2=sysconf("msg_setting_init_ask2",QObject::tr("Are you sure you want to restore settings?"));
    write.askBody=ask1+QStringLiteral("\n")+QObject::tr("Appearance, clock, sound, power save and media playback settings.")
        +QStringLiteral("\n\n")+ask2;
    write.proceedText=firstLine(sysconf("msg_initializing",QObject::tr("Restoring default settings...\nDo not turn off the system.")));
    write.okText=firstLine(sysconf("msg_initialized",QObject::tr("Restore completed.\nPress the %e button to restart.")));
    write.failText=sysconf("msg_error_init",QObject::tr("An error occurred during the restore operation."));
    write.stage=WriteStage::Ask;
    settingsWrite_=write;
    qInfo().noquote()<<QStringLiteral("settings: write stage=ask key=%1 ask=msg_setting_init_ask1+ask2 "
        "proceed=msg_initializing finish=msg_initialized+msg_error_init source=sysconf_plugin")
        .arg(write.key);
    interactionAudio_.play(InteractionAudio::Cue::Confirm);
    showConfirm(write.label,write.askBody,[this]{startSettingsWritePage();});
    emit changed();
}
void Shell::startSettingsWritePage() {
    if(settingsWrite_.key.isEmpty())return;
    if(settingsWrite_.asyncAutostart) {
        settingsWrite_.stage=WriteStage::Proceed;
        busy_=true;busyClock_.start();
        status_=settingsWrite_.proceedText;
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        qInfo().noquote()<<QStringLiteral("settings: write stage=proceed key=%1 page=busy async=autostart text=\"%2\"")
            .arg(settingsWrite_.key,settingsWrite_.proceedText);
        emit changed();
        const quint64 token=settingsWriteToken_;
        const int asked=settingsWrite_.value.toInt();
        autostart::setEnabledAsync(asked==1,[this,token,asked](bool ok,const QString& err){
            if(token!=settingsWriteToken_ || settingsWrite_.stage!=WriteStage::Proceed)return;
            QString error=err;
            const int read=host::hostChoiceIndex(settingsWrite_.key);
            if(ok && read!=asked) {
                ok=false;
                error=QObject::tr("the computer still reports item %1 of the list (asked for %2)").arg(read).arg(asked);
            } else if(!ok && error.isEmpty()) {
                error=QObject::tr("the computer refused the write (it still reads %1)").arg(read);
            }
            completeSettingWrite(ok,error);
        });
        return;
    }
    if(settingsWrite_.slow) {
        // The console's *_proceed page: the busy page holds the screen while the write runs. This build's
        // write is one store call, so the page is held for a minimum visible time (a fit: no local artifact
        // times the console's proceed page) and the write itself runs when it expires.
        settingsWrite_.stage=WriteStage::Proceed;
        busy_=true;busyClock_.start();
        status_=settingsWrite_.proceedText;
        interactionAudio_.play(InteractionAudio::Cue::Confirm);
        qInfo().noquote()<<QStringLiteral("settings: write stage=proceed key=%1 page=busy text=\"%2\"")
            .arg(settingsWrite_.key,settingsWrite_.proceedText);
        emit changed();
        QTimer::singleShot(kWriteProceedMinMs,this,&Shell::runSettingWrite);
        return;
    }
    runSettingWrite();
}
// ---- Restart / Sleep / Turn Off feedback -----------------------------------------------------------------
// The console's own restart and sleep screens are not traced (PARITY-SWEEP-3), so this raises no new art:
// a message page (it replaces the list, so nothing collides with it) with one plain line says what was
// asked for, from the confirm until the request has taken effect. The lead gives the page a frame before a
// blocking call (SetSuspendState) or the end of the process; the safety release covers a restart that was
// cancelled by a program or by the user. The busy page was tried first: over the root list it drew its line
// on top of the focused row's description.
namespace {
constexpr int kPowerLeadMs=250;
constexpr int kPowerPendingMs=30000;   // a shutdown that has not ended this program by then was cancelled
constexpr int kPowerDryRunHoldMs=2000; // a dry run never takes effect, so the page is shown briefly and dropped
}
void Shell::holdPowerPage(const QString& title,const QString& text) {
    ++powerHoldToken_;
    powerHeld_=true;
    showMessage(title,text,MessageKind::Page);
    powerMessage_=message_;
    qInfo().noquote()<<QStringLiteral("power: notice page raised \"%1\"").arg(text);
    emit changed();
}
void Shell::releasePowerPage(const QString& why) {
    if(!powerHeld_)return;
    ++powerHoldToken_;
    powerHeld_=false;
    // Only the page this raised: a person may have dismissed it, and another message may be up by now.
    if(message_==powerMessage_ && messageKind_==MessageKind::Page)clearMessage();
    powerMessage_.clear();
    qInfo().noquote()<<QStringLiteral("power: notice page released (%1)").arg(why);
    emit changed();
}
void Shell::runPowerAction(const QString& busyText,const QString& failTitle,bool returnsAfterEffect,std::function<bool(QString*)> act) {
    holdPowerPage(failTitle,busyText);
    const quint64 token=powerHoldToken_;
    QTimer::singleShot(kPowerLeadMs,this,[this,failTitle,returnsAfterEffect,act=std::move(act),token]{
        if(token!=powerHoldToken_)return;
        QString error;
        const bool dry=powerDryRun();
        const bool ok=act(&error);   // Sleep blocks here until the PC resumes
        if(!ok) {
            releasePowerPage(QStringLiteral("refused"));
            showMessage(failTitle,error,MessageKind::Page);
            emit changed();
            return;
        }
        if(returnsAfterEffect) { releasePowerPage(QStringLiteral("the request returned")); return; }
        const int hold=dry?kPowerDryRunHoldMs:kPowerPendingMs;
        QTimer::singleShot(hold,this,[this,token,dry]{
            if(token==powerHoldToken_)
                releasePowerPage(dry?QStringLiteral("dry run: nothing was requested"):QStringLiteral("still running after the request; it may have been cancelled"));
        });
    });
}
void Shell::runSettingWrite() {
    if(settingsWrite_.key.isEmpty())return;
    QString error;
    bool ok=false;
    if(settingsWrite_.resetAll) {
        // Restore Default Settings keeps its one atomic write (settings_menu.cpp) and its own error string;
        // this chain owns the pages around it. The write raises its own page, so the finish page below
        // replaces it in the same turn and no frame shows the intermediate one.
        restoreDefaultSettings();
        ok=preferences_.error().isEmpty();
        if(!ok)error=preferences_.error();
    } else if(settingsWrite_.host) {
        const QString key=settingsWrite_.key;
        ok=key=="host/volume"?host::setMasterVolume(settingsWrite_.value.toInt())
            :key=="host/muted"?host::setMasterMuted(settingsWrite_.value.toBool())
            :host::setHostChoice(key,settingsWrite_.value.toInt());
        if(ok) {
            // The read-back is the write's own proof: the console's row shows the value it stored, so this
            // one does not report success on a call that returned true and changed nothing.
            if(key=="host/volume") {
                const int read=host::masterVolume(),asked=settingsWrite_.value.toInt();
                if(read>=0 && std::abs(read-asked)>1) {
                    ok=false;
                    error=QObject::tr("the endpoint still reads %1%").arg(read);
                }
            } else if(key=="host/muted") {
                if(host::masterMuted()!=settingsWrite_.value.toBool()) {
                    ok=false;
                    error=QObject::tr("the endpoint still reads %1").arg(host::masterMuted()?QObject::tr("muted"):QObject::tr("unmuted"));
                }
            } else {
                const int read=host::hostChoiceIndex(key);
                if(read!=settingsWrite_.value.toInt()) {
                    ok=false;
                    error=QObject::tr("the computer still reports item %1 of the list (asked for %2)")
                        .arg(read).arg(settingsWrite_.value.toInt());
                }
            }
        } else {
            // The host layer answers with a bool, so the observed value is the error: the write was refused
            // and the computer still reports what it had. Naming that reading is more use than "failed".
            const QString read=key=="host/volume"?QString::number(host::masterVolume())+"%"
                :key=="host/muted"?(host::masterMuted()?QObject::tr("On"):QObject::tr("Off"))
                :QString::number(host::hostChoiceIndex(key));
            error=QObject::tr("the computer refused the write (it still reads %1)").arg(read);
        }
    } else {
        if(settingsWrite_.themeToSystem)
            ok=preferences_.setValues({{"appearance/theme",QString{}},{"appearance/background",0}});
        // Classic is the system theme on the classic background: no theme file, background 1 (the sentinel is never stored).
        else if(settingsWrite_.key==QLatin1String("appearance/theme") && settingsWrite_.value.toString()==QLatin1String(kClassicThemeValue))
            ok=preferences_.setValues({{"appearance/theme",QString{}},{"appearance/background",1}});
        // A theme file picked from the list brings its own background, as the Install picker's choice does
        // (setValues theme + background 2): writing the theme alone left the wave behind it.
        else if(settingsWrite_.key==QLatin1String("appearance/theme") && !settingsWrite_.value.toString().isEmpty())
            ok=preferences_.setValues({{"appearance/theme",settingsWrite_.value},{"appearance/background",2}});
        else ok=preferences_.setValue(settingsWrite_.key,settingsWrite_.value);
        if(!ok)error=lastPreferencesError_.isEmpty()?preferences_.error():lastPreferencesError_;
        if(ok)applyPreferences();
    }
    completeSettingWrite(ok,error);
}
void Shell::completeSettingWrite(bool ok,const QString& error) {
    if(settingsWrite_.key.isEmpty())return;
    settingsWrite_.result=ok?settingsWrite_.okText:settingsWrite_.failText+QStringLiteral(": ")+error;
    if(settingsWrite_.stage==WriteStage::Proceed) {
        busy_=false;status_.clear();
    }
    settingsWrite_.stage=ok?WriteStage::FinishOk:WriteStage::FinishFailed;
    interactionAudio_.play(ok?InteractionAudio::Cue::Accept:InteractionAudio::Cue::Error);
    qInfo().noquote()<<QStringLiteral("settings: write stage=%1 key=%2 value=\"%3\"%4")
        .arg(ok?QStringLiteral("finish-ok"):QStringLiteral("finish-failed"),settingsWrite_.key,
             settingsWrite_.valueText,
             ok?QString{}:QStringLiteral(" error=\"")+error+QStringLiteral("\""));
    const QString title=settingsWrite_.label.isEmpty()?assets_.text("explore_plugin_full","msg_setting",QObject::tr("Settings")):settingsWrite_.label;
    showMessage(title,ok?settingsWrite_.okText+"\n\n"+settingsWrite_.valueText
                        :settingsWrite_.failText+"\n\n"+error,MessageKind::Page);
    emit changed();
}
void Shell::finishSettingWrite() {
    if(settingsWrite_.stage!=WriteStage::FinishOk && settingsWrite_.stage!=WriteStage::FinishFailed)return;
    ++settingsWriteToken_;
    const QString key=settingsWrite_.key;
    const bool ok=settingsWrite_.stage==WriteStage::FinishOk;
    // A failed write leaves the list up (the console's refused choice keeps the page and its focus, so the
    // user can pick another item; SETTINGS-FIRMWARE 16.5's disabled-chip run stays at depth 2), and only a
    // successful one returns to the row list with the new value on the row.
    const bool pop=ok && settingsWrite_.popBand && !pages_.isEmpty();
    settingsWrite_=SettingsWrite{};
    if(pop)pages_.removeLast();
    qInfo().noquote()<<QStringLiteral("settings: write stage=done key=%1 result=%2 returned depth=%3 selection=%4")
        .arg(key,ok?QStringLiteral("ok"):QStringLiteral("failed"))
        .arg(pages_.size()).arg(pages_.isEmpty()?selections_[category_]:pages_.last().selection);
    emit changed();
}
void Shell::cancelSettingWrite(const QString& why) {
    if(settingsWrite_.stage==WriteStage::None)return;
    ++settingsWriteToken_;
    qInfo().noquote()<<QStringLiteral("settings: write stage=cancelled key=%1 (%2)").arg(settingsWrite_.key,why);
    if(settingsWrite_.stage==WriteStage::Proceed) {
        busy_=false;status_.clear();
    }
    settingsWrite_=SettingsWrite{};
}
// Rebuilds the open page in place after a removal, and closes it when the last row goes: the list the
// user is looking at must be the list that exists, and an empty list says so instead of showing zero rows.
void Shell::reloadContinueWatching() {
    if(pages_.isEmpty() || !pages_.last().continuePage)return;
    auto rows=continueWatchingRows();
    if(rows.isEmpty()) {
        pages_.removeLast();
        qInfo().noquote()<<"continue watching: the list is empty; the page closed";
        showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
        emit changed();
        return;
    }
    auto& page=pages_.last();
    const QString previous=page.entries.value(page.selection).id;
    page.entries=std::move(rows);
    page.selection=0;
    for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==previous){page.selection=i;break;}
    qInfo().noquote()<<QString("continue watching: page rebuilt with %1 row(s)").arg(page.entries.size());
}
void Shell::removeContinueEntry(const QString& id,const QString& title) {
    auto map=resumeMap(preferences_.value("media/resume").toString());
    if(!map.contains(id)){qWarning().noquote()<<"continue: nothing to remove for"<<id;return;}
    const QString path=map.value(id).toObject().value("path").toString();
    map.remove(id);
    preferences_.setValue("media/resume",resumeJson(map));
    qInfo().noquote()<<QString("continue: removed %1 (%2) from Continue Watching; %3 still remembered")
        .arg(title.isEmpty()?QFileInfo(path).fileName():title,QDir::toNativeSeparators(path)).arg(map.size());
    reloadContinueWatching();
}
void Shell::startQueuedMedia() {
    stopPreviewAudio();
    if(jellyfinQueue_){startJellyfinMedia();return;}
    const auto* selected=mediaQueue_.current();if(!selected)return;
    const auto item=*selected; // player callbacks must not invalidate the selected queue entry
    ++mediaRequest_;mediaOpen_=true;mediaTitle_=item.title;loading_=true;status_.clear();
    mediaArtist_.clear();mediaTagTitle_.clear();mediaAlbum_.clear();mediaCover_=QImage();
    // A saved position resumes here; the seek itself happens on LoadedMedia. msg_play_begin set the one-shot
    // flag that skips this row's own record, and it is consumed here so the next title resumes normally.
    resumePath_=item.path;
    resumePending_=playFromBeginning_?0:resumePositionFor(item.path);
    playFromBeginning_=false;
    if(resumePending_>0) {
        const qint64 seconds=resumePending_/1000;
        status_=QObject::tr("Resuming at %1:%2").arg(seconds/60).arg(seconds%60,2,10,QChar('0'));
    }
    for(int i=0;i<entries().size();++i)if(entries()[i].action==Action::File && entries()[i].value==item.path){currentSelection()=i;break;}
    emit mediaFrame({});
    // A media server's item is its http URL (dlna_shell.cpp); everything else is a local path.
    const bool remote=item.path.startsWith(QLatin1String("http://")) || item.path.startsWith(QLatin1String("https://"));
    const auto source=remote?QUrl(item.path):QUrl::fromLocalFile(item.path);
    if(player_->source()==source){loading_=false;player_->setPosition(0);}else player_->setSource(source);
    player_->play();
    if(qEnvironmentVariableIsSet("XMB_MEDIA_TRACE"))qInfo()<<"media queue: play"<<mediaQueue_.currentIndex()+1<<"of"<<mediaQueue_.items().size()<<item.title;
    emit changed();
}
// A queue that ran out of playable files closes the player surface before its error page goes up: the page used to be
// drawn over a half-open player (a music page for a video, track counts, the play-state hint line). The photo path
// (a picture that cannot be opened) already works this way.
void Shell::abandonFailedMedia() {
    mediaOpen_=false;mediaQueue_.clear();mediaFailures_=0;mediaDisplayPinned_=false;resumePath_.clear();resumePending_=0;
    status_.clear();player_->setSource({});emit mediaFrame({});
    subtitleTracks_.clear();subtitleTrackIndex_=-1;subtitleCueNumber_=0;subtitleMediaPath_.clear();++subtitleGeneration_;
    audioTracks_.clear();audioRejected_.clear();activeAudioTrack_=-1;mediaChapters_.clear();
}
void Shell::advanceMedia(bool failed,const QString& error) {
    if(jellyfinQueue_) {
        // The failing stream's own record and URL are read before finishJellyfinPlayback() clears them.
        const auto issue=jellyfinStreamIssue_;const QUrl streamUrl=jellyfinPlayback_.url;const QString finishedId=jellyfinPlayback_.itemId;
        finishJellyfinPlayback(!failed);
        if(failed){++mediaRequest_;jellyfinRequest_=0;loading_=false;player_->stop();status_="Playback stopped";beginJellyfinFailureReport(error,issue,streamUrl);emit changed();return;}
        // An episode that ended asks the server what comes next (Play Next Episode); the queue waits for the answer.
        if(beginNextEpisodeLookup(finishedId))return;
    }
    advanceMediaQueue(failed,error);
}
// What happens when a title ends or fails and nothing else is offered: the next row of the queue, or the end of it.
void Shell::advanceMediaQueue(bool failed,const QString& error) {
    if(mediaQueue_.empty())return;
    if(failed) {
        if(qEnvironmentVariableIsSet("XMB_MEDIA_TRACE"))qInfo()<<"media queue: rejected"<<mediaTitle_<<error;
        if(++mediaFailures_>=mediaQueue_.items().size()) {
            ++mediaRequest_;loading_=false;player_->stop();
            abandonFailedMedia();
            showMessage("No playable files remain in this queue.",error,MessageKind::Page);emit changed();return;
        }
    } else mediaFailures_=0;
    // Errors skip Repeat One; otherwise a broken file could retry forever.
    const int next=mediaQueue_.next(!failed);
    if(next<0) {
        // A video that ran to the end of its queue leaves the player and returns to the XMB (owner decision 2026-11-21);
        // music keeps its page, and a failed title keeps the error page below. XMB_VIDEO_END_STAY=1 restores the old
        // black "End of queue" screen. The decision is taken before stop(): hasVideo() is about the loaded source.
        const bool finishedVideo=!failed && videoOpen();
        ++mediaRequest_;loading_=false;player_->stop();status_="End of queue";
        if(finishedVideo && qEnvironmentVariable("XMB_VIDEO_END_STAY")!=QLatin1String("1")) {
            touch();
            if(qEnvironmentVariableIsSet("XMB_MEDIA_TRACE"))qInfo()<<"media queue: video ended, returning to the XMB";
            // Not back(): a message page that is open would swallow it and leave the finished player on screen.
            closeMediaPlayback();emit changed();return;
        }
        if(failed){abandonFailedMedia();showMessage("This file could not be played.",error,MessageKind::Page);}
        if(qEnvironmentVariableIsSet("XMB_MEDIA_TRACE"))qInfo()<<"media queue: stopped at end";
        emit changed();return;
    }
    startQueuedMedia();
}
void Shell::skipMedia(int direction) {
    touch();
    touch();if(!mediaOpen_ || !message_.isEmpty() || !direction)return;
    if(photoOpen()){stepPhoto(direction<0?-1:1);return;}
    // A title with chapter marks skips by chapter first; with none left in that direction it moves in the queue.
    if(mediaChapters_.size()>1 && player_->isSeekable()) {
        const qint64 target=jfplayer::chapterSkipTarget(mediaChapters_,player_->position(),direction);
        if(target>=0) {
            qInfo().noquote()<<"media: chapter skip"<<direction<<"from"<<player_->position()<<"to"<<target;
            player_->setPosition(target);emit changed();return;
        }
    }
    const int next=direction<0?mediaQueue_.previous():mediaQueue_.next(false);
    if(next>=0){mediaFailures_=0;startQueuedMedia();}
}
void Shell::cycleMediaRepeat() {
    touch();
    if(mediaOpen_ && !photoOpen() && message_.isEmpty())preferences_.setValue("media/repeatMode",(mediaRepeatMode()+1)%3);
}
void Shell::toggleMediaShuffle() {
    touch();
    if(mediaOpen_ && !photoOpen() && message_.isEmpty())preferences_.setValue("media/shuffle",!preferences_.value("media/shuffle").toBool());
}
// The music page's tag accessors (audit/MUSIC-PLAYER.md). Qt reports the tags on the player's metaData; the
// cover is the embedded CoverArtImage / ThumbnailImage, else a folder/cover picture beside a local file.
void Shell::readMediaTags() {
    if(jellyfinQueue_)return;
    const auto tags=player_->metaData();
    mediaTagTitle_=tags.value(QMediaMetaData::Title).toString().trimmed();
    mediaArtist_=tags.value(QMediaMetaData::ContributingArtist).toString().trimmed();
    if(mediaArtist_.isEmpty())mediaArtist_=tags.value(QMediaMetaData::AlbumArtist).toString().trimmed();
    mediaAlbum_=tags.value(QMediaMetaData::AlbumTitle).toString().trimmed();
    QImage cover;
    {
        const auto value=tags.value(QMediaMetaData::CoverArtImage);
        if(value.canConvert<QImage>())cover=value.value<QImage>();
    }
    if(cover.isNull()) {
        const QFileInfo file(player_->source().toLocalFile());
        const auto folderCover=[&]()->QImage {
            if(!file.isFile())return {};
            for(const char* stem:{"folder","cover","front","albumart"})
                for(const char* suffix:{".jpg",".jpeg",".png"}) {
                    QImage candidate;
                    if(candidate.load(file.absoluteDir().filePath(QString::fromLatin1(stem)+QString::fromLatin1(suffix))))
                        return candidate;
                }
            return {};
        };
        cover=folderCover();
    }
    if(!cover.isNull() && (cover.width()>512||cover.height()>512))
        cover=cover.scaled(512,512,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    mediaCover_=cover;
}
QString Shell::mediaTrackTitle() const {
    if(!mediaTagTitle_.isEmpty())return mediaTagTitle_;
    const auto* item=mediaQueue_.current();
    return item?item->title:mediaTitle_;
}
QString Shell::mediaCodec() const {
    const auto* item=mediaQueue_.current();
    return item?QFileInfo(item->path).suffix().toLower():QString{};
}
int Shell::mediaTrackNumber() const { return mediaQueue_.empty()?0:mediaQueue_.currentIndex()+1; }
int Shell::mediaTrackCount() const { return int(mediaQueue_.items().size()); }
bool Shell::mediaShuffle() const { return preferences_.value("media/shuffle").toBool(); }
QString Shell::mediaQueueSummary() const {
    if(!mediaOpen_ || photoOpen() || mediaQueue_.empty())return {};
    // A music queue counts tracks; a video queue is a list of titles, so it shows only its numeric position (and
    // nothing for a single title), without the music word "Track".
    const bool videoQueue=videoOpen() || videoPending();
    QString result=videoQueue
        ?QString::fromStdString(playerchrome::videoQueuePosition(mediaQueue_.currentIndex(),int(mediaQueue_.items().size())))
        :QString("Track %1 of %2").arg(mediaQueue_.currentIndex()+1).arg(mediaQueue_.items().size());
    const auto dotted=[&](const QString& part) {
        if(!result.isEmpty())result+=QStringLiteral("  ")+QChar(0x00B7)+QStringLiteral("  ");
        result+=part;
    };
    if(preferences_.value("media/shuffle").toBool())dotted(QStringLiteral("Shuffle"));
    if(mediaRepeatMode()==1)dotted(QStringLiteral("Repeat One"));else if(mediaRepeatMode()==2)dotted(QStringLiteral("Repeat All"));
    if(player_->playbackState()==QMediaPlayer::PausedState)dotted(QStringLiteral("Paused"));
    if(!status_.isEmpty())dotted(status_);
    return result;
}
bool Shell::chapterSelectorVisible() const {
    videopanel::ChapterContext context;
    context.jellyfin=mediaProvider()=="Jellyfin";
    context.video=videoOpen();
    context.seekable=mediaSeekable();
    context.chapterCount=int(mediaChapters_.size());
    return videopanel::chapterSelectorVisible(context);
}
bool Shell::mediaSeekable() const { return mediaOpen_ && !photoOpen() && player_->isSeekable(); }
QString Shell::openMediaOption(const QString& key) {
    if(!videoOpen() || busy() || !message_.isEmpty() || psMenu_)return {};
    if(key!="audio" && key!="subtitle" && key!="extras" && key!="chapters")return {};
    touch();
    if(key=="chapters" && !chapterSelectorVisible()) {
        // The slot is hidden without chapter marks, so this only happens if the marks vanished under the focus.
        interactionAudio_.play(InteractionAudio::Cue::Error);
        return tr("This title has no chapters.");
    }
    playerPanelKind_=key=="audio"?PlayerPanelKind::Audio:key=="subtitle"?PlayerPanelKind::Subtitle:key=="chapters"?PlayerPanelKind::Chapters:PlayerPanelKind::Extras;
    buildPlayerOptions();
    // The console refuses an empty selector with its own sentence; this build adds why, from the row it would list.
    if(playerPanelKind_==PlayerPanelKind::Audio || playerPanelKind_==PlayerPanelKind::Subtitle) {
        bool anyTrack=false;
        QString reason;
        for(const auto& row:options_) {
            const bool placeholder=!row.enabled && row.index<0 && (row.command==OptionCommand::SubtitlesOff || row.command==OptionCommand::AudioTrack);
            if(row.command==OptionCommand::SubtitlesOff && row.enabled)continue;   // the Off row is not a choice
            if(placeholder){reason=row.note;continue;}
            anyTrack=true;
        }
        if(!anyTrack) {
            resetOptions();
            const bool audio=playerPanelKind_==PlayerPanelKind::Audio;
            const QString sentence=audio?assets_.text("videoplayer_plugin","msg_error_no_audio","There is no audio.")
                                         :assets_.text("videoplayer_plugin","msg_error_no_subtitle","There are no subtitle options available.");
            interactionAudio_.play(InteractionAudio::Cue::Error);
            qInfo().noquote()<<"shell: playback"<<key<<"panel refused:"<<sentence<<reason;
            emit changed();
            return reason.isEmpty()?sentence:sentence+QLatin1Char(' ')+reason;
        }
    }
    optionsOpen_=true;optionsSelection_=0;
    for(int i=0;i<options_.size();++i)if(options_[i].active){optionsSelection_=i;break;}
    interactionAudio_.play(InteractionAudio::Cue::Options);
    QStringList titles;for(const auto& option:options_)titles<<option.title;
    qInfo().noquote()<<"shell: playback panel opened kind="<<key<<"rows="<<options_.size()<<optionsTitle_<<titles.join('|');
    emit changed();
    return {};
}
Shell::MediaCodecInfo Shell::mediaCodecInfo() const {
    MediaCodecInfo info;
    if(!videoOpen())return info;
    if(mediaProvider()=="Jellyfin" && !jellyfinPlayback_.streams.isEmpty()) {
        for(const auto& stream:jellyfinPlayback_.streams) {
            if(stream.type=="Video" && info.video.isEmpty())info.video=stream.codec;
            if(stream.type=="Audio" && info.audio.isEmpty()){info.audio=stream.codec;info.channels=stream.channels;}
        }
        return info;
    }
    const auto tags=player_->metaData();
    const auto video=tags.value(QMediaMetaData::VideoCodec);
    const auto audio=tags.value(QMediaMetaData::AudioCodec);
    if(video.isValid())info.video=QMediaFormat::videoCodecName(video.value<QMediaFormat::VideoCodec>());
    if(audio.isValid())info.audio=QMediaFormat::audioCodecName(audio.value<QMediaFormat::AudioCodec>());
    info.videoKbps=tags.value(QMediaMetaData::VideoBitRate).toInt()/1000;
    info.audioKbps=tags.value(QMediaMetaData::AudioBitRate).toInt()/1000;
    return info;
}
void Shell::notePlayerInfo(const char* icon,const QString& text) {
    // "Subtitles 2: English" / "Audio 1: Japanese 5.1" -> the part after the colon; a row with none is used whole.
    QString shown=text;
    const int colon=shown.indexOf(QStringLiteral(": "));
    if(colon>=0 && colon<14)shown=shown.mid(colon+2);
    playerInfoIcon_=QString::fromLatin1(icon);playerInfoText_=shown.trimmed();++playerInfoSerial_;
    qInfo().noquote()<<"shell: player information"<<playerInfoIcon_<<playerInfoText_;
}
void Shell::openMediaInformation() {
    if(!mediaOpen_ || busy())return;
    QStringList rows;
    rows<<tr("Source: %1").arg(mediaProvider());
    if(!photoOpen()) {
        rows<<tr("Position: %1").arg(MediaControls::formatTime(mediaPosition()));
        if(mediaDuration()>0)rows<<tr("Duration: %1").arg(MediaControls::formatTime(mediaDuration()));
    } else if(!photo_.isNull())rows<<tr("Dimensions: %1 × %2").arg(photo_.width()).arg(photo_.height());
    showMessage(mediaTitle_,rows.join('\n'),MessageKind::Page);emit changed();
}
void Shell::togglePhotoFill() {
    if(!photoOpen() || busy())return;
    touch();
    if(preferences_.setValue("photo/fit",photoFill()?0:1)){showPhoto();emit changed();}
}
void Shell::cyclePhotoInterval() {
    if(!photoOpen() || busy())return;
    touch();
    static const QVector<int> intervals{1000,3000,5000,10000,30000};
    const int index=intervals.indexOf(photoInterval());
    preferences_.setValue("photo/interval",intervals[(index+1)%intervals.size()]);
    emit changed();
}
void Shell::rotatePhoto(int delta) {
    touch();
    touch();
    if(!photoOpen() || photo_.isNull() || !delta)return;
    // 90 degrees per press, either way, kept inside 0..270. The console rotates from its photo control
    // panel (MEDIA-PANELS-FIRMWARE 6.2); the panel is not drawn here, so this is the native binding the
    // keyboard keeps (Q/E, and the script's ROTATELEFT/ROTATERIGHT tokens).
    photoRotation_=(photoRotation_+delta*90+360)%360;
    showPhoto();
    qInfo().noquote()<<"photo: rotated to"<<photoRotation_<<"degrees";
    emit changed();
}
bool Shell::photoOpen()const{return mediaOpen_ && !jellyfinQueue_ && categories_[category_].id=="photo";}
void Shell::showPhoto(){if(!photo_.isNull())emit mediaFrame(photo_.transformed(QTransform().rotate(photoRotation_)));}
void Shell::galleryMessage(const QString& text){showMessage(text,MessageKind::Page);emit changed();}
QStringList Shell::photoLibraryRoots() const {
    const QString root=preferences_.value("library/photo").toString();
    return root.isEmpty()?QStringList{}:QStringList{root};
}
void Shell::openGalleryPhotos(const QStringList& paths,int index,bool slideshow) {
    // Photo Gallery hand-off (audit/PHOTO-GALLERY.md): the existing viewer over one pile's files. The gallery is entered
    // from the Photo column, so openFile() takes its photo branch; Circle closes the viewer and the view's gallery
    // is still open underneath. stepPhoto() steps through these paths while they are set.
    if(paths.isEmpty() || categories_[category_].id!="photo" || loading_)return;
    galleryPaths_=paths;galleryIndex_=std::clamp(index,0,int(paths.size())-1);
    Entry file;file.id=QStringLiteral("gallery:photo");file.title=QFileInfo(paths[galleryIndex_]).fileName();
    file.action=Action::File;file.value=paths[galleryIndex_];
    openFile(file);
    if(slideshow)slideshow_.start(preferences_.value("photo/interval").toInt());
    emit changed();
}
void Shell::stepPhoto(int delta) {
    if(loading_)return;
    if(!galleryPaths_.isEmpty()) {
        // Opened from the Photo Gallery: step through that pile's files, not the folder listing.
        const int count=int(galleryPaths_.size());int next=galleryIndex_+delta;
        if(next<0 || next>=count) {
            if(slideshow_.isActive() && preferences_.value("media/repeat").toBool())next=(next%count+count)%count;
            else{slideshow_.stop();return;}
        }
        galleryIndex_=next;
        Entry file;file.id=QStringLiteral("gallery:photo");file.title=QFileInfo(galleryPaths_[next]).fileName();
        file.action=Action::File;file.value=galleryPaths_[next];
        openFile(file);emit changed();return;
    }
    const auto& files=entries();
    for(int i=selection()+delta;i>=0 && i<files.size();i+=delta)if(files[i].action==Action::File){const auto file=files[i];currentSelection()=i;openFile(file);emit changed();return;}
    if(slideshow_.isActive() && preferences_.value("media/repeat").toBool()) {
        for(int i=0;i<files.size();++i)if(files[i].action==Action::File){const auto file=files[i];currentSelection()=i;openFile(file);emit changed();return;}
    }
    slideshow_.stop();
}
void Shell::setPhotoAsWallpaper() {
    if(!photoOpen() || photoPath_.isEmpty())return;
    const QString path=photoPath_;
    // photoviewer_plugin msg_wallpaper_overwrite_ask: the console asks before the current wallpaper is replaced.
    showConfirm(assets_.text("photoviewer_plugin","msg_set_as_wallpaper",tr("Set as Wallpaper")),
        assets_.text("photoviewer_plugin","msg_wallpaper_overwrite_ask",tr("Do you want to overwrite the wallpaper?")),
        [this,path]{chooseWallpaper(path);qInfo().noquote()<<"photo: set as wallpaper"<<QDir::toNativeSeparators(path);});
    emit changed();
}
void Shell::stopSlideshow(){if(slideshow_.isActive()){slideshow_.stop();emit changed();}}
void Shell::setSlideshowIntervalMs(int ms){slideshowIntervalMs_=std::max(0,ms);if(slideshow_.isActive() && ms>0)slideshow_.setInterval(ms);emit changed();}
bool Shell::photoRepeat() const { return preferences_.value("media/repeat").toBool(); }
void Shell::togglePhotoRepeat(){preferences_.setValue("media/repeat",!photoRepeat());emit changed();}
void Shell::togglePlayback(){
    touch();if(!mediaOpen_)return;
    if(photoOpen()){if(slideshow_.isActive())slideshow_.stop();else slideshow_.start(slideshowIntervalMs_>0?slideshowIntervalMs_:preferences_.value("photo/interval").toInt());emit changed();return;}
    if(player_->playbackState()==QMediaPlayer::PlayingState)player_->pause();else if(!player_->source().isEmpty()){status_.clear();if(player_->playbackState()==QMediaPlayer::StoppedState)player_->setPosition(0);player_->play();}
    emit changed();
}
void Shell::touch(){
    // One funnel for "the user did something". Every input entry point calls it, and View's key, mouse,
    // wheel and pad handlers reach it through noteActivity(), so the console's power rule holds: any
    // activity ends the current idle period AND re-arms the display-off request, so a later idle period may
    // ask again (FIDELITY-BEHAVIOUR S2). Before this, host::noteUserActivity() had no caller and the only
    // re-arm was the display-on notification, so an ignored request repeated on the 60 s window.
    idleTimeOverride_=-1;activity_.restart();host::noteUserActivity();
}
QString Shell::appRegistryPath()const{return QDir(dataDirectory_).filePath("apps.json");}
bool Shell::idleDisplayAllowed()const{return !mediaOpen_ && !gameRunning() && !installerRunning() && message_.isEmpty() && !QApplication::activeModalWidget();}
bool Shell::mediaPaused()const{return photoOpen()?!slideshow_.isActive():player_->playbackState()!=QMediaPlayer::PlayingState;}
bool Shell::videoOpen()const{return mediaOpen_ && player_->hasVideo();}
bool Shell::videoPending()const{
    if(!mediaOpen_ || photoOpen() || player_->hasVideo())return false;
    const auto* item=mediaQueue_.current();
    if(!item)return false;
    if(jellyfinQueue_)return !jellyfinAudio_.value(item->path);
    return playerchrome::isVideoPath(item->path.toStdString());
}
void Shell::seekMedia(qint64 delta){
    if(!mediaOpen_ || photoOpen() || !player_->isSeekable())return;
    touch();
    const qint64 from=player_->position();
    const qint64 target=MediaControls::seekTarget(from,player_->duration()>0?player_->duration():-1,delta);
    player_->setPosition(target);
    emit mediaSeeked(target);
    // XMB_MEDIA_TRACE=1: the seek pair's actual result, so a scripted run can prove what the input did
    // without reading pixels. The video player's L2/R2 binding (the firmware's Fast Reverse/Forward,
    // MEDIA-PANELS-FIRMWARE 3.4/3.6) drives this same method; Left/Right keeps the keyboard binding.
    if(qEnvironmentVariableIsSet("XMB_MEDIA_TRACE"))
        qInfo().noquote()<<"media: seek"<<delta<<"ms from"<<from<<"to"<<player_->position();
    emit changed();
}
void Shell::toggleMediaDisplay() {
    // SELECT in the video container (audit/MEDIA-PANELS-FIRMWARE.md 3.4/3.6; FIDELITY-BEHAVIOUR I48). The
    // evidence for the binding is the container's own text: msg_display_display_with_icon is "Display " +
    // U+F88E, and friendim_plugin's msg_select_gaiji is U+F88E, so the container labels SELECT "Display".
    // What it displays is this player's own chrome - the time bar and the six-slot hint strip - which is what
    // View hides after MEDIA-PANELS 4.3's 3 s. Pinning keeps it up; releasing hands it back to that timer.
    if(!mediaOpen_ || photoOpen())return;
    touch();
    mediaDisplayPinned_=!mediaDisplayPinned_;
    qInfo().noquote()<<"media: display"<<(mediaDisplayPinned_?"pinned":"released")<<"(SELECT)";
    emit changed();
}
void Shell::applyPreferences(){
    audio_->setVolume(preferences_.value("audio/volume").toInt()/100.f);audio_->setMuted(preferences_.value("audio/muted").toBool());
    if(previewAudio_){previewAudio_->setVolume(preferences_.value("audio/volume").toInt()/100.f*0.65f);previewAudio_->setMuted(preferences_.value("audio/muted").toBool());}
    interactionAudio_.setEnabled(preferences_.value("audio/keyTone").toBool() && !preferences_.value("audio/muted").toBool());
    interactionAudio_.setVolume(preferences_.value("audio/volume").toInt()/100.f);
    if(slideshow_.isActive())slideshow_.setInterval(preferences_.value("photo/interval").toInt());
    mediaQueue_.setRepeat(static_cast<PlaybackQueue::Repeat>(mediaRepeatMode()));
    mediaQueue_.setShuffle(preferences_.value("media/shuffle").toBool());
    // `appearance/tvColumn` is the one preference that changes the category set, so it is applied here with
    // every other stored setting: hiding or restoring the column is an erase/insert of one entry, and the
    // open page stack is untouched because no page belongs to a column.
    syncTvColumn();
    loadTheme();
}
// The tenth column's switch. The console's own rule (category_tv.xml) is that the column exists only when
// something is registered to it: its root view lists nothing but content providers, so an unregistered console
// draws nine categories. This build's TV column is where an imported channel app - and the Jellyfin surface -
// lives, so the preference defaults to ON and turning it off is the console-parity state (nine columns, every
// icon after Video in the console's own cell).
bool Shell::tvColumnVisible() const {
    // 1. The environment override: the capture switch, and the only form available before the store can hold
    //    the key (preferences.cpp's bounded key table is a returned hunk, see the audit section).
    const auto raw=qEnvironmentVariable("XMB_TV_COLUMN").trimmed().toLower();
    if(!raw.isEmpty())return !(raw=="0" || raw=="off" || raw=="false" || raw=="no");
    // 2. The store. An unset key means ON, so a data directory that never wrote it keeps today's XMB.
    const auto stored=preferences_.value("appearance/tvColumn");
    return stored.isValid()?stored.toBool():true;
}
void Shell::syncTvColumn() {
    const bool want=tvColumnVisible();
    int at=-1;
    for(int i=0;i<categories_.size();++i)if(categories_[i].id==QStringLiteral("tv")){at=i;break;}
    if(want) {
        if(at>=0 || tvCategory_.id.isEmpty())return;
        // Back where it was authored: between Video and Game, which is where the bar draws it.
        int before=categories_.size();
        for(int i=0;i<categories_.size();++i)if(categories_[i].id==QStringLiteral("game")){before=i;break;}
        categories_.insert(before,tvCategory_);
        selections_.insert(before,0);
        if(category_>=before)++category_;
        qInfo().noquote()<<QStringLiteral("xmb: tv column restored at %1 (categories %2) preference=appearance/tvColumn")
            .arg(before).arg(int(categories_.size()));
        return;
    }
    if(at<0)return;
    tvCategory_=categories_[at];tvColumnStashed_=true;
    categories_.removeAt(at);
    selections_.removeAt(at);
    if(category_==at)category_=std::max(0,at-1);
    else if(category_>at)--category_;
    qInfo().noquote()<<QStringLiteral("xmb: tv column hidden (categories %1) preference=appearance/tvColumn - "
        "the bar reflows to the console's nine; the Jellyfin and channel rows live in that column and are not "
        "reachable until it is shown again").arg(int(categories_.size()));
}
void Shell::loadTheme() {
    // D6: safe mode draws the default theme; the stored choice is untouched and applies again on a normal start.
    const auto path=diagnostics::safeMode()?QString{}:preferences_.value("appearance/theme").toString();
    if(path==theme_.path)return;
    theme_={};theme_.path=path; // a theme that can't be read stays chosen and shows the system's own pieces
    interactionAudio_.setThemeSounds({}); // switching to Original or a failed theme clears previous overrides
    if(path.isEmpty())return;
    QString error;const auto p3t=P3t::load(path,&error);
    if(p3t.isNull()){showMessage(QFileInfo(path).fileName(),error,MessageKind::Page);qWarning().noquote()<<"theme:"<<path<<error;return;}
    const QString resolvedName=p3t.localizedName();
    theme_.name=resolvedName.isEmpty()?QFileInfo(path).completeBaseName():resolvedName;
    theme_.author=p3t.author();theme_.genre=p3t.genre();theme_.version=p3t.infoVersion();
    theme_.comment=p3t.comment();theme_.url=p3t.url();
    theme_.background=p3t.background();theme_.backgrounds=p3t.backgrounds();theme_.notification=p3t.notification();
    theme_.icons=p3t.icons();theme_.pointers=p3t.pointers();
    if(p3t.hasScene())theme_.sceneBytes=p3t.sceneBytes();
    else if(p3t.dynamic())qInfo().noquote()<<"theme:"<<theme_.name<<"animated scene could not be parsed; using still background";
    // The theme's appearance selections (THEMES 6): font 0 Original / 1 Rounded / 2 Pop maps to the assets' font
    // style 0 Rodin / 1 Seurat / 2 VAGRundschriftDLig, so Rounded -> 2 and Pop -> 1; colour 0 follows the month,
    // 1..12 pins a month's palette. A theme without the element leaves -1 (the user's own choice applies).
    const int fontSel=p3t.fontSelection();
    theme_.font=fontSel<0?-1:(fontSel==0?0:(fontSel==1?2:1));
    theme_.color=p3t.colorSelection();
    interactionAudio_.setThemeSounds(p3t.sounds());
    qInfo().noquote()<<"theme:"<<theme_.name<<"background"<<theme_.background.size()<<(p3t.hasScene()?"(has an animated scene: drawn as a still unless XMB_RAF_THEMES=0; never animated)":"")<<"icons"<<theme_.icons.size()<<"font"<<theme_.font<<"color"<<theme_.color;
}
qint64 Shell::mediaPosition()const{return player_->position();}
qint64 Shell::mediaDuration()const{return player_->duration();}
QStringList Shell::libraryRoots() const {
    QStringList roots;
    for(const char* kind:{"video","music","photo"}) {
        const QString root=preferences_.value(QStringLiteral("library/")+QLatin1String(kind)).toString();
        if(!root.isEmpty())roots<<root;
    }
    return roots;
}
QString Shell::deleteRefusal(const Entry& entry) {
    if(entry.action!=Action::File)return tr("Only files can be deleted here.");
    fileOps_.setAllowedRoots(libraryRoots());
    return fileOps_.checkDeletable(entry.value);
}
void Shell::deleteLocalFile(const Entry& entry) {
    const QString path=entry.value,title=entry.title;
    showConfirm(assets_.text("explore_plugin_full","msg_del_content_ask","The content will be deleted.\nAre you sure you want to continue?"),
                tr("It is moved to the Recycle Bin."),[this,path,title]{
        fileOps_.setAllowedRoots(libraryRoots());
        fileOpsRequest_=fileOps_.deleteToRecycleBin({path});fileOpsKind_=QStringLiteral("delete");
        loading_=true;status_=assets_.text("explore_plugin_full","msg_deleting","Deleting...");
        busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();   // indeterminate until the shell reports item counts
        qInfo().noquote()<<"files: delete asked for"<<title;
        emit changed();
    });
}
void Shell::startMultiSelect(const QString& kind) {
    multiSelect_=true;multiSelectKind_=kind;checkedIds_.clear();copyPlural_=false;
    status_=QObject::tr("Cross marks a file, Triangle decides, Circle cancels.");
    interactionAudio_.play(InteractionAudio::Cue::Confirm);
    qInfo().noquote()<<"shell: multi-select started kind="<<kind;
    emit changed();
}
void Shell::exitMultiSelect() {
    multiSelect_=false;multiSelectKind_.clear();checkedIds_.clear();copyPlural_=false;
    status_.clear();
    interactionAudio_.play(InteractionAudio::Cue::Back);
    qInfo().noquote()<<"shell: multi-select cancelled";
    emit changed();
}
void Shell::toggleMarked(const Entry& entry) {
    if(entry.id.isEmpty() || entry.action!=Action::File || !optionIsLocalContent(entry)) {
        interactionAudio_.play(InteractionAudio::Cue::Error);
        emit changed();
        return;
    }
    const bool marked=checkedIds_.contains(entry.id);
    if(marked)checkedIds_.remove(entry.id);else checkedIds_.insert(entry.id);
    status_=QObject::tr("%1 selected").arg(checkedIds_.size());
    interactionAudio_.play(InteractionAudio::Cue::Move);
    qInfo().noquote()<<"shell: multi-select toggle"<<(marked?"off":"on")<<entry.title
        <<"marked="<<checkedIds_.size();
    emit changed();
}
void Shell::buildMultiSelectOptions() {
    resetOptions();
    const bool copy=multiSelectKind_==QLatin1String("copy");
    optionsTitle_=assets_.text("explore_plugin_full",copy?"msg_copy_plural":"msg_del_plural",
                               copy?assets_.text("explore_plugin_full","msg_copy_plural","Copy Multiple"):assets_.text("explore_plugin_full","msg_del_plural","Delete Multiple"));
    // msg_select_all / msg_deselect_all / msg_fix are the firmware's own decide-button labels
    // (RCO-OBJECT-MODEL.md: cmdbtn_select_all / cmdbtn_deselect_all / cmdbtn_decide_src -> "OK").
    addOption({"msg_select_all","Select All"},OptionCommand::SelectAll,"multi-select");
    addOption({"msg_deselect_all","Clear All"},OptionCommand::DeselectAll,"multi-select");
    addOption({"msg_fix","OK"},OptionCommand::MultiSelectDecide,"multi-select",true,
              copy?tr("Copies the marked files."):tr("Moves the marked files to the Recycle Bin."));
    addOption({"msg_cancel","Cancel"},OptionCommand::MultiSelectCancel,"multi-select");
    optionsSelection_=0;
}
void Shell::openCopyDestinations(const QString& here,const QStringList& sources) {
    copyTargets_.clear();
    optionsParent_=options_;optionsNested_=true;
    optionsTitle_=assets_.text("explore_plugin_full","msg_copy","Copy");
    options_.clear();
    static const char* const kinds[][2]={{"video","Video Library"},{"music","Music Library"},{"photo","Photo Library"}};
    for(const auto& kind:kinds) {
        const QString root=preferences_.value(QStringLiteral("library/")+QLatin1String(kind[0])).toString();
        if(root.isEmpty() || QDir::cleanPath(root)==QDir::cleanPath(here))continue;
        MenuOption row{tr(kind[1]),OptionCommand::CopyTarget};
        row.index=int(copyTargets_.size());row.note=QDir::toNativeSeparators(root);
        fileOps_.setAllowedRoots(libraryRoots());
        const QString refusal=fileOps_.checkCopy(sources,root);
        if(!refusal.isEmpty()){row.enabled=false;row.note=refusal;}
        copyTargets_<<root;options_.push_back(row);
    }
    MenuOption same{tr("This Folder"),OptionCommand::CopyTarget};
    same.index=int(copyTargets_.size());same.note=tr("Makes a numbered copy next to the original.");
    copyTargets_<<here;options_.push_back(same);
    optionsSelection_=0;
}
void Shell::runPluralDelete() {
    const QStringList sources=markedSources();
    if(sources.isEmpty())return;
    multiSelect_=false;multiSelectKind_.clear();checkedIds_.clear();copyPlural_=false;
    fileOps_.setAllowedRoots(libraryRoots());
    fileOpsRequest_=fileOps_.deleteToRecycleBin(sources);fileOpsKind_=QStringLiteral("delete");
    loading_=true;status_=assets_.text("explore_plugin_full","msg_deleting","Deleting...");
    busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    qInfo().noquote()<<"files: delete asked for"<<sources.size()<<"files";
    emit changed();
}
void Shell::refreshDirectory(){
    if(!mediaOpen_ && !pages_.isEmpty() && pages_.last().jellyfin) {
        const auto page=pages_.last();
        if(!page.jellyfinMusic.isEmpty()){loadJellyfinMusicPage(page.jellyfinMusic,page.jellyfinParent,page.jellyfinLibrary,page.title,page.jellyfinStart,true);return;}
        loadJellyfinPage(page.jellyfinParent,page.title,page.jellyfinStart,page.jellyfinViews,true);return;
    }
    // The download page has no directory to rescan: F5 is another Steam scan, rebuilt into the same page.
    if(!mediaOpen_ && !pages_.isEmpty() && pages_.last().downloads){reloadSteamDownloads();return;}
    // The Continue Watching page has nothing on disk to rescan either: F5 rebuilds it from the remembered
    // positions, which is also what picks up a file that has reappeared or gone since the page opened.
    if(!mediaOpen_ && !pages_.isEmpty() && pages_.last().continuePage){reloadContinueWatching();emit changed();return;}
    if(pages_.isEmpty() && !mediaOpen_) {
        if(categories_[category_].id=="friends")refreshDiscordFriends(true);else refreshContent();
        return;
    }
    if(pages_.isEmpty() || pages_.last().directory.isEmpty() || mediaOpen_)return;
    loading_=true;status_=QObject::tr("Reading media folder...");
    const auto kind=categories_[category_].id;
    // A rescan of a page that is already open (F5 / Refresh Directory) is reported when it lands.
    directoryRefresh_=true;
    scanRequest_=library_.scan(pages_.last().directory,kind=="photo"?MediaKind::Photo:kind=="music"?MediaKind::Music:MediaKind::Video);
    qInfo().noquote()<<QStringLiteral("busy: page_busy raised (list rescan) page=\"%1\" request=%2")
        .arg(QDir::toNativeSeparators(pages_.last().directory)).arg(scanRequest_);
    emit changed();
}
void Shell::rebuildUsers(){
    auto& users=categories_[0].entries;
    // A rebuild from a store change (Automatic Login, a rename) keeps the cursor on the user row it was on; any
    // other state lands on the logged-in user, as before.
    QString keepFocus;
    if(const int at=selections_.isEmpty()?-1:selections_[0];at>=0 && at<users.size() && users[at].action==Action::SelectUser)
        keepFocus=users[at].value;
    // category_user.xml's root view: #seg_poweroff, then user://localhost/create, then the users (console frame
    // col-users-r00 / users-row1-turn-off-system). The power row's art is explore_category_user:tex_power_off.
    users={item("poweroff",assets_.text("explore_plugin_full","msg_power_off_console2",QObject::tr("Turn Off System")),"tex_power_off","explore_category_user",Action::TurnOffSystem),
           item("new-user",assets_.text("explore_plugin_full","msg_new_user_create","Create New User"),"item_tex_NewUser","explore_category_user",Action::CreateUser)};
    users[1].themeIcon="icon_newuser";
    // Host extensions after the power row: the PC's own Restart and Sleep (system_power.h). Sleep is listed only
    // when the PC has a sleep state. Both ask first; the console's own Turn Off stays the first row.
    {
        auto restart=item("restart",QObject::tr("Restart System"),"tex_power_off","explore_category_user",Action::RestartSystem);
        restart.detail=QObject::tr("Restarts this PC.");
        QVector<Entry> extra{restart};
        if(canSleep()) {
            auto sleep=item("sleep",QObject::tr("Sleep"),"tex_power_off","explore_category_user",Action::SleepSystem);
            sleep.detail=QObject::tr("Puts this PC to sleep; any button on a paired remote or keyboard wakes it.");
            extra.push_back(sleep);
        }
        // Desktop Mode (PHASES-HTPC D1; INFERRED placement: the firmware has no such rows). Switch keeps the process
        // alive and hidden; Exit quits with code 0 so the kiosk watchdog stops. Both ask first.
        auto toDesktop=item("desktop-switch",QObject::tr("Switch to Desktop"),"tex_power_off","explore_category_user",Action::SwitchToDesktop);
        toDesktop.detail=QObject::tr("Hides the XMB and leaves it running; the PS button, the tray icon or launching the XMB again brings it back.");
        auto exitDesktop=item("desktop-exit",QObject::tr("Exit to Desktop"),"tex_power_off","explore_category_user",Action::ExitToDesktop);
        exitDesktop.detail=QObject::tr("Closes the XMB and stops the kiosk watchdog.");
        extra.push_back(toDesktop);extra.push_back(exitDesktop);
        for(int i=0;i<extra.size();++i)users.insert(1+i,extra[i]);
    }
    for(const auto& profile:profiles_.profiles()) {
        // The console draws a user as the default avatar (explore_plugin_full:tex_Avatar_Default, col-users-r00), not
        // user_tex_login (the 40x17 arrow); explore_category_user:item_tex_NewUser is the smiley-with-plus, while
        // explore_plugin_full's same-named art is the house-on-a-disc.
        users.push_back(item(profile.id,profile.name,"tex_Avatar_Default","explore_plugin_full",Action::SelectUser,profile.id));
        users.last().themeIcon="icon_user";
        // P4: a chosen icon (a firmware explore/user picture or the user's own copied picture) replaces that art.
        // The row keeps the icon box (iconSized), and the view draws artwork before a theme's icon_user.
        if(const auto icon=userIconImage(profile);!icon.isNull()){users.last().artwork=icon;users.last().iconSized=true;}
        if(profile.id==profiles_.activeId())selections_[0]=int(users.size())-1;
    }
    refreshUserInfoPages();
    // The Steam account surface (FIDELITY-BEHAVIOUR U4). It is a native-only row: the 4.93 console's account
    // story is the PSN binding, which has no local implementation, and the data layer's two-step switch prompt
    // had no UI at all. It sits last in the column, after the users, because it is about the Steam client on
    // this computer rather than a user of the XMB. The icon is the firmware's own account item art from the
    // PSN category container (item_tex_account), not a new texture.
    {
        auto steam=item("steam-accounts",QObject::tr("Steam Account"),"item_tex_account","explore_category_psn",Action::SteamAccounts);
        steam.themeIcon="icon_accountmanage";
        users.push_back(std::move(steam));
    }
    // P3 logged out: the console's category_user_login.xml root is #seg_poweroff then user://localhost/users -
    // the power row and the user list, without Create New User (user://localhost/create is only in the signed-in
    // category_user.xml). The host Restart/Sleep rows stay with the power row; the native Steam Account row,
    // which belongs to a signed-in session, is left out (INFERRED placement for both native rows). Focus rests
    // on the last user (INFERRED: no login-column frame exists).
    if(loggedOut_) {
        users.erase(std::remove_if(users.begin(),users.end(),[](const Entry& e){
            return e.id==QStringLiteral("new-user") || e.id==QStringLiteral("steam-accounts");}),users.end());
    }
    const QString focused=keepFocus.isEmpty()?profiles_.activeId():keepFocus;
    for(int i=0;i<users.size();++i)if(users[i].action==Action::SelectUser && users[i].value==focused)selections_[0]=i;
    if(loggedOut_)loginCategories_={categories_[0]};
    else loginCategories_.clear();
}
// The surfaces a signed-in user owns end on a switch and on Log Out: playback, pages, panels and messages.
void Shell::endUserSurfaces(){
    stopPreviewAudio();
    ++mediaRequest_;++photoRequest_;jellyfinRequest_=0;finishJellyfinPlayback();jellyfinQueue_=false;mediaOpen_=false;galleryPaths_.clear();
    mediaQueue_.clear();mediaFailures_=0;slideshow_.stop();photo_={};photoRotation_=0;player_->stop();player_->setSource(QUrl{});
    resumePath_.clear();resumePending_=0;mediaDisplayPinned_=false;loading_=false;status_.clear();
    pages_.clear();resetOptions();clearMessage();
}
// Log Out (explore_plugin_full msg_logout, asked with msg_logout_ask). The session's surfaces end and the XMB
// becomes the login column; profiles.json keeps the last user as activeId, and the settings stay that user's
// until another is picked (INFERRED: nothing on the login column reads them but volume and key tones).
void Shell::logOut(){
    if(loggedOut_)return;
    const QString was=profiles_.activeId();
    endUserSurfaces();
    loggedOut_=true;
    category_=0;
    selections_[0]=-1;   // the login column opens on the user who just logged out (INFERRED, no frame)
    rebuildUsers();
    qInfo().noquote()<<"profiles: logged out"<<was<<"- login column rows="<<categories_[0].entries.size();
    emit changed();
}
// --- Users > Steam Account (FIDELITY-BEHAVIOUR U4) -------------------------------------------------
// The data layer has carried the account list and the honest two-step handoff since audit/STEAM-ACCOUNTS.md
// (scanSteamAccounts, steamSwitchPlanFor, SteamSwitchConfirmation); there was no surface. The console has no
// analogue at all - its account surface is the PSN binding, which this build does not implement - and no
// firmware frame for a console account-switch page exists under C:\dev\out (the captures hold the Users
// column, the create-user page and the PSN column only). So this is NOT a reconstruction of a console page:
// it is this app's ordinary page class - rows, vertical()/activate()/back(), the column cross-fade - carrying
// the data layer's own text. The account-switch confirmation is the existing two-answer box, which is also
// how the console's own Yes/No pages are drawn.
bool Shell::steamAccountsOpen() const {
    for(const auto& page:pages_)if(page.steamAccounts)return true;
    return false;
}
// One row of the Steam Account page; also used to re-mark an open page after the active account changed.
Entry Shell::steamAccountRow(const SteamAccount& account,bool anyActive) const {
    auto e=item("steam-account:"+account.steamId64,
        account.personaName.isEmpty()?account.accountName:account.personaName,
        "item_tex_account","explore_category_psn",Action::SteamAccountSwitch,account.steamId64);
    // The current account is marked where every row shows its value: Steam's own active record is the
    // dot the Users column already uses; when the client is signed out, the account its own auto-login
    // marker names is named in words instead, because nothing is signed in to mark.
    if(account.active)e.fieldValue=QString(QChar(0x25cf));
    else if(account.autoLogin && !anyActive)e.fieldValue=assets_.text("explore_plugin_full","msg_auto_signin",QObject::tr("Auto Sign-In"));
    QString detail=account.accountName;
    if(account.lastLoginUnix>0)
        detail+=" "+QObject::tr("Last used %1").arg(QDateTime::fromSecsSinceEpoch(account.lastLoginUnix).toString("yyyy/MM/dd"));
    else detail+=" "+QObject::tr("No recorded sign-in");
    if(account.active)detail+=" - "+QObject::tr("signed in");
    e.detail=detail;
    return e;
}
void Shell::openSteamAccounts() {
    steamAccountsError_.clear();
    steamAccounts_=scanSteamAccounts(steamRoot_,&steamAccountsError_);
    const QString title=QObject::tr("Steam Account");
    if(steamAccounts_.isEmpty()) {
        const QString reason=!steamAccountsError_.isEmpty()?steamAccountsError_
            :QObject::tr("The Steam client on this computer remembers no account. Sign in once in Steam, then reopen this page.");
        qWarning().noquote()<<"steam accounts: no page:"<<reason;
        showMessage(title,reason,MessageKind::Page);
        emit changed();
        return;
    }
    const bool anyActive=std::any_of(steamAccounts_.cbegin(),steamAccounts_.cend(),[](const SteamAccount& a){return a.active;});
    Page page;page.title=title;page.steamAccounts=true;
    for(const auto& account:steamAccounts_)page.entries.push_back(steamAccountRow(account,anyActive));
    {
        // SteamCMD's settings page (audit/STEAMCMD.md): installs without the Steam window, signed in on this keyboard.
        auto e=item("steamcmd:open",QObject::tr("SteamCMD"),"item_tex_plain_folder","explore_plugin_full",Action::SteamCmd,QStringLiteral("open"));
        e.detail=steamCmdReady()?QObject::tr("Set up. Installs and updates games without the Steam window."):QObject::tr("Install, update and check Steam games without the Steam window.");
        page.entries.push_back(std::move(e));
    }
    if(!steamAccountsError_.isEmpty())
        qWarning().noquote()<<"steam accounts: partial list:"<<steamAccountsError_;
    qInfo().noquote()<<QStringLiteral("steam accounts: page opened rows=%1 active=%2 steamExe=%3")
        .arg(page.entries.size()).arg(anyActive?1:0)
        .arg(steamAccounts_.isEmpty()?QString{}:steamSwitchPlanFor(steamAccounts_.first(),steamRoot_).steamExe);
    // Verification hook, beside the item-menu and store dumps a scripted run already asks for: the page's
    // rows and the honest switch plan per account, so U4 is checkable without reading pixels.
    if(qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES")) {
        QJsonArray rows;
        for(const auto& account:steamAccounts_) {
            QString planError;
            const auto prompt=steamSwitchPlanFor(account,steamRoot_,&planError);
            rows.push_back(QJsonObject{{"steamId64",account.steamId64},{"accountName",account.accountName},
                {"personaName",account.personaName},{"active",account.active},{"autoLogin",account.autoLogin},
                {"switchPossible",prompt.possible},{"alreadyActive",prompt.alreadyActive},
                {"clientSignedIn",prompt.clientSignedIn},{"steps",prompt.steps.size()},
                {"blocked",prompt.blocked.body},{"error",planError}});
        }
        QFile file(qEnvironmentVariable("XMB_DUMP_ENTRIES")+".steam-accounts.json");
        if(file.open(QIODevice::WriteOnly))
            file.write(QJsonDocument(QJsonObject{{"title",title},{"rows",rows},{"count",rows.size()},
                {"error",steamAccountsError_}}).toJson());
    }
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::steamAccountSelected(const QString& steamId64) {
    const auto it=std::find_if(steamAccounts_.cbegin(),steamAccounts_.cend(),
        [&](const SteamAccount& a){return a.steamId64==steamId64;});
    if(it==steamAccounts_.cend())return;
    QString error;
    steamSwitch_=steamSwitchPlanFor(*it,steamRoot_,&error);
    steamSwitchId_=steamId64;
    if(!steamSwitch_.possible || steamSwitch_.steps.size()!=2) {
        // Not possible, or nothing to switch: the data layer's own blocked text is the result page, and its
        // machine-facing reason goes to the log. Nothing is started.
        const QString body=steamSwitch_.blocked.body.isEmpty()?error:steamSwitch_.blocked.body;
        qWarning().noquote()<<"steam: switch not started:"<<(error.isEmpty()?body:error);
        showMessage(steamSwitch_.blocked.heading.isEmpty()?QObject::tr("Steam Account"):steamSwitch_.blocked.heading,
            body,MessageKind::Page);
        emit changed();
        return;
    }
    // The two-step model starts here; the first box is step 1 and only its accepted answer advances it.
    steamSwitchHold_=qEnvironmentVariableIsSet("XMB_STEAM_SWITCH_HOLD");
    steamSwitchConfirmation_=SteamSwitchConfirmation{};
    steamSwitchConfirmation_.stage=SteamSwitchConfirmation::Stage::ConfirmClose;
    qInfo().noquote()<<QStringLiteral("steam: switch requested account=%1 steps=%2 hold=%3")
        .arg(steamSwitch_.accountLabel).arg(steamSwitch_.steps.size()).arg(steamSwitchHold_?1:0);
    steamSwitchNextStep();
}
void Shell::steamSwitchNextStep() {
    if(steamSwitch_.steps.size()!=2)return;
    const bool first=steamSwitchConfirmation_.stage==SteamSwitchConfirmation::Stage::ConfirmClose;
    const auto& step=steamSwitch_.steps.at(first?0:1);
    qInfo().noquote()<<QStringLiteral("steam: prompt %1 heading=\"%2\" confirm=\"%3\" cancel=\"%4\" "
        "nothing started yet")
        .arg(first?1:2).arg(step.heading,step.confirmLabel,step.cancelLabel);
    showConfirm(step.heading,step.body,[this]{steamSwitchConfirmed();});
    steamPrompt_=true;
    emit changed();
}
void Shell::steamSwitchConfirmed() {
    const auto before=steamSwitchConfirmation_.stage;
    if(!steamSwitchConfirmation_.confirm()) {
        steamSwitchCancel(QStringLiteral("the confirmation model refused the step"));
        return;
    }
    qInfo().noquote()<<QStringLiteral("steam: step %1 accepted (%2/2)")
        .arg(before==SteamSwitchConfirmation::Stage::ConfirmClose?1:2).arg(steamSwitchConfirmation_.accepted);
    if(steamSwitchConfirmation_.ready()){steamSwitchRun();return;}
    steamSwitchNextStep();
}
void Shell::steamSwitchRun() {
    // Both steps are accepted, so the switch may run (steam_switch.h): close the client, select the account for
    // Steam's own automatic sign-in (only an account with a saved sign-in), start the client again with no
    // account argument, and watch Steam's own ActiveUser. The XMB never passes -login, a name, a password or a
    // token. A dry run of the same model is logged first, so the record shows the exact command lines and the
    // exact writes, and that nothing ran early.
    steamPrompt_=false;
    const auto account=std::find_if(steamAccounts_.cbegin(),steamAccounts_.cend(),
        [&](const SteamAccount& a){return a.steamId64==steamSwitchId_;});
    if(account==steamAccounts_.cend()) {
        steamSwitchResult(false,QObject::tr("The account is no longer in the Steam client's list."));
        return;
    }
    if(steamSwitcher_ && steamSwitcher_->running()) {
        showMessage(QObject::tr("Steam Account"),QObject::tr("A Steam account switch is already running."),MessageKind::Page);
        emit changed();
        return;
    }
    const auto dry=steamSwitchDryRun(*account,steamRoot_);
    for(const auto& line:dry.commands)qInfo().noquote()<<"steam: dry run command:"<<line;
    for(const auto& line:dry.actions)qInfo().noquote()<<"steam: dry run action:"<<line;
    if(steamSwitchHold_)
        qInfo().noquote()<<QStringLiteral("steam: handoff held (XMB_STEAM_SWITCH_HOLD=1): %1 ; %2")
            .arg(dry.commands.value(0),dry.commands.value(1));
    SteamSwitchOptions options;
    options.steamRoot=steamSwitch_.steamRoot;
    options.steamExe=steamSwitch_.steamExe;
    options.steamId64=steamSwitch_.steamId64;
    options.accountName=steamSwitch_.accountName;
    options.personaName=steamSwitch_.accountLabel;
    options.select=steamSwitch_.automatic;
    options.hold=steamSwitchHold_;
    // Scripted-run seams (documented in audit/STEAM-ACCOUNT-SWITCH.md): a shorter verify wait.
    bool numeric=false;
    const int verifyMs=qEnvironmentVariable("XMB_STEAM_SWITCH_VERIFY_MS").toInt(&numeric);
    if(numeric && verifyMs>=500 && verifyMs<=300000)options.verifyTimeoutMs=verifyMs;
    const bool noProcesses=qEnvironmentVariableIsSet("XMB_STEAM_SWITCH_NOPROC");
    steamSwitcher_=new SteamAccountSwitcher(options,noProcesses?makeNullSteamProcessControl():makeSystemSteamProcessControl(steamHideActive()?steamhide::startArguments(true):QStringList()),this);
    connect(steamSwitcher_,&SteamAccountSwitcher::progress,this,[this](const QString& text){steamSwitchStatus(text);});
    connect(steamSwitcher_,&SteamAccountSwitcher::finished,this,[this](const SteamSwitchResult& result){steamSwitchFinished(result);});
    steamSwitchStatus(steamSwitch_.automatic?QObject::tr("Switching to %1").arg(steamSwitch_.accountLabel)
                                            :QObject::tr("Restarting Steam"));
    steamSwitcher_->start();
}
// The status page: one Page message that the switch keeps rewriting while it is the page on screen. Cross
// dismisses it and the switch carries on; the result then arrives as a notice instead.
void Shell::steamSwitchStatus(const QString& body) {
    const QString title=QObject::tr("Steam Account");
    if(!steamStatusText_.isEmpty() && message_!=steamStatusText_)return;   // dismissed: wait for the result notice
    showMessage(title,body,MessageKind::Page);
    steamStatusText_=message_;
    qInfo().noquote()<<"steam: switch status:"<<body;
    emit changed();
}
void Shell::steamSwitchFinished(const SteamSwitchResult& result) {
    const QString title=QObject::tr("Steam Account");
    QString body=result.message;
    if(result.outcome==SteamSwitchResult::Outcome::SignedIn)
        body+=QStringLiteral("\n\n")+QObject::tr("Steam signed in by itself with the sign-in it had saved. The XMB entered no password.");
    if(!result.backupPath.isEmpty() && result.changed)
        body+=QStringLiteral("\n\n")+QObject::tr("A copy of Steam's previous account file is next to it: %1").arg(QFileInfo(result.backupPath).fileName());
    qInfo().noquote()<<QStringLiteral("steam: handoff %1 outcome=%2: %3")
        .arg(result.ok?QStringLiteral("finished"):QStringLiteral("failed")).arg(int(result.outcome)).arg(result.message);
    const bool pageIsOurs=!steamStatusText_.isEmpty() && message_==steamStatusText_;
    if(pageIsOurs) {
        steamStatusText_.clear();
        showMessage(title,body,MessageKind::Page);
        steamStatusText_=message_;
    } else {
        steamStatusText_.clear();
        notify(title,result.message);
    }
    steamAccounts_=scanSteamAccounts(steamRoot_);   // the next selection sees Steam's new record
    if(result.outcome!=SteamSwitchResult::Outcome::NotRunning && result.outcome!=SteamSwitchResult::Outcome::Failed)armSteamSweep(15000);
    steamAccountWatch_.reset();
    if(steamSwitchRefreshesLibrary(result.outcome)) {
        QString active;for(const auto& a:steamAccounts_)if(a.active){active=a.personaName;break;}
        steamLibraryAccountChanged(steamRefreshName(result.signedInAs,active,steamSwitch_.accountLabel));
    } else if(steamSwitchWatchesActiveUser(result.outcome)) {
        // The user is still signing in inside Steam: the sweep (it already watches this window) reports the account
        // once Steam does, and sweepSteamWindows refreshes then. Only runs when the Steam hide feature is active.
        armSteamSweep(10*60*1000);
    }
    if(steamSwitcher_){steamSwitcher_->deleteLater();steamSwitcher_=nullptr;}
    emit changed();
}
void Shell::steamSwitchResult(bool ok,const QString& error) {
    steamPrompt_=false;
    const QString title=QObject::tr("Steam Account");
    const QString body=ok?steamSwitch_.outcomeText
        :QObject::tr("The account handoff did not start. %1").arg(error);
    qInfo().noquote()<<QStringLiteral("steam: handoff %1%2").arg(ok?QStringLiteral("started"):QStringLiteral("failed"),
        ok?QString{}:QStringLiteral(": ")+error);
    showMessage(title,body,MessageKind::Page);
    emit changed();
}
void Shell::steamSwitchCancel(const QString& why) {
    steamPrompt_=false;
    if(steamSwitchConfirmation_.stage!=SteamSwitchConfirmation::Stage::Cancelled)
        steamSwitchConfirmation_.cancel();
    qInfo().noquote()<<QStringLiteral("steam: switch cancelled (%1); nothing was started").arg(why);
    steamSwitch_=SteamSwitchPrompt{};
}
void Shell::createUser(const QString& name){profiles_.create(name);}
// ---- Playlists (playlist_plugin; playlists.h) -----------------------------------------------------------
// The Playlists folder lists "Create New Playlist" first (category_music.xml seg_playlist_fixed_items:
// msg_create_new_playlist, tex_add_playlist) and then the user's playlists of the column's kind, each with
// playlist_plugin's own "%1 Tracks" / "%1 Images" count. A playlist opens as a page of its files in order, so
// Play on one of them queues the whole playlist from there (openFile queues a page's File rows).
QString Shell::playlistCountText(const QString& type,int count) const {
    const bool photo=type=="photo";
    const char* key=count==1?(photo?"msg_image_count_value":"msg_track_count_value"):(photo?"msg_images_count_value":"msg_tracks_count_value");
    const QString fallback=count==1?(photo?assets_.text("explore_plugin_full","msg_image_count_value","%1 Image"):assets_.text("explore_plugin_full","msg_track_count_value","%1 Track")):(photo?assets_.text("explore_plugin_full","msg_images_count_value","%1 Images"):assets_.text("explore_plugin_full","msg_tracks_count_value","%1 Tracks"));
    return assets_.text("playlist_plugin",key,fallback).arg(count);
}
QVector<Entry> Shell::playlistsRows(const QString& type) {
    const QString container=QStringLiteral("explore_category_")+type;
    QVector<Entry> rows;
    rows.push_back(item(QStringLiteral("playlist:new"),assets_.text("playlist_plugin","msg_create_new_playlist","Create New Playlist"),
                        QStringLiteral("tex_add_playlist"),container,Action::CreatePlaylist,type));
    for(const auto& playlist:playlists_.list(type)) {
        auto row=item(QStringLiteral("playlist:")+playlist.id,playlist.name,QStringLiteral("tex_playlist"),container,Action::Playlist,playlist.id);
        row.detail=playlistCountText(type,int(playlist.items.size()));
        rows.push_back(std::move(row));
    }
    return rows;
}
QVector<Entry> Shell::playlistRows(const QString& id) {
    QVector<Entry> rows;
    const auto* playlist=playlists_.find(id);
    if(!playlist)return rows;
    const bool photo=playlist->type=="photo";
    for(int i=0;i<playlist->items.size();++i) {
        const QString path=playlist->items[i];
        auto row=item(QStringLiteral("playlistitem:%1").arg(i),QFileInfo(path).completeBaseName(),
                      photo?QStringLiteral("photo_tex_album_pic"):QStringLiteral("music_tex_album_pic"),
                      QStringLiteral("explore_plugin_full"),Action::File,path);
        if(!QFileInfo::exists(path)) {
            // A missing file stays listed with the reason, and is not queued (openFile queues File rows only).
            row.action=Action::Unavailable;row.disabled=true;
            row.detail=tr("Missing - this file is not on disk any more. Triangle removes it from the playlist.");
        }
        rows.push_back(std::move(row));
    }
    return rows;
}
void Shell::openPlaylists(const QString& type) {
    if(pages_.size()>=32){showMessage(QObject::tr("The maximum folder depth has been reached."),MessageKind::Page);return;}
    if(!playlists_.writable()){showMessage(playlists_.error(),MessageKind::Page);return;}
    Page page;page.title=assets_.text(QStringLiteral("explore_category_")+type,"msg_playlists","Playlists");
    page.entries=playlistsRows(type);page.playlistsType=type;
    qInfo().noquote()<<"playlists:"<<type<<"folder opened with"<<page.entries.size()-1<<"playlist(s)";
    pages_.push_back(std::move(page));
}
void Shell::openPlaylist(const QString& id) {
    const auto* playlist=playlists_.find(id);
    if(!playlist)return;
    if(pages_.size()>=32){showMessage(QObject::tr("The maximum folder depth has been reached."),MessageKind::Page);return;}
    auto rows=playlistRows(id);
    if(rows.isEmpty()) {
        // explore_plugin's hint for an empty playlist names the Edit option as the way to add content.
        showMessage(assets_.text("explore_plugin_full","msg_to_add_content_playlist_select_edit","To add content to this playlist, select [Edit] from the options menu."),MessageKind::Inline);
        emit changed();
        return;
    }
    Page page;page.title=playlist->name;page.entries=std::move(rows);page.playlistId=id;
    qInfo().noquote()<<"playlists: opened"<<playlist->name<<"with"<<page.entries.size()<<"item(s)";
    pages_.push_back(std::move(page));
}
// Rebuilds every open playlist page in place after a change, keeping each page's selection in range. A page
// whose playlist was deleted, or emptied, closes along with anything above it.
void Shell::refreshPlaylistPages() {
    for(int p=0;p<pages_.size();++p) {
        auto& page=pages_[p];
        if(!page.playlistsType.isEmpty())page.entries=playlistsRows(page.playlistsType);
        else if(!page.playlistId.isEmpty()) {
            if(!playlists_.find(page.playlistId)){pages_.resize(p);break;}
            page.entries=playlistRows(page.playlistId);
            if(page.entries.isEmpty()){pages_.resize(p);break;}
        } else continue;
        page.selection=std::clamp(page.selection,0,std::max(0,int(page.entries.size())-1));
    }
}
void Shell::createPlaylist(const QString& type,const QString& name) {
    QString id;
    const auto result=playlists_.create(type,name,&id);
    if(result!=PlaylistStore::Result::Ok){showPlaylistResult(result);emit changed();return;}
    qInfo().noquote()<<"playlists: created"<<type<<"playlist"<<name.trimmed();
    refreshPlaylistPages();
    // Focus the new playlist on the open Playlists page.
    if(!pages_.isEmpty() && pages_.last().playlistsType==type)
        for(int i=0;i<pages_.last().entries.size();++i)if(pages_.last().entries[i].value==id){pages_.last().selection=i;break;}
    interactionAudio_.play(InteractionAudio::Cue::Confirm);
    emit changed();
}
bool Shell::playlistInfo(const QString& id,QString* name,QString* type,QStringList* items) const {
    const auto* playlist=playlists_.find(id);
    if(!playlist)return false;
    if(name)*name=playlist->name;
    if(type)*type=playlist->type;
    if(items)*items=playlist->items;
    return true;
}
// Every local file of one kind under the chosen library folders (Preferences library/<kind>), for the editor's
// source pane: sorted by name, bounded at 5000 files, links not followed.
QStringList Shell::playlistLibraryFiles(const QString& type) const {
    static const QSet<QString> music{QStringLiteral("mp3"),QStringLiteral("flac"),QStringLiteral("wav"),QStringLiteral("m4a"),
        QStringLiteral("ogg"),QStringLiteral("aac"),QStringLiteral("wma"),QStringLiteral("opus")};
    static const QSet<QString> photo{QStringLiteral("png"),QStringLiteral("jpg"),QStringLiteral("jpeg"),QStringLiteral("bmp"),
        QStringLiteral("webp"),QStringLiteral("gif"),QStringLiteral("tif"),QStringLiteral("tiff")};
    const auto& suffixes=type=="photo"?photo:music;
    const QString root=preferences_.value(QStringLiteral("library/")+type).toString();
    QStringList files;
    if(root.isEmpty() || !QFileInfo(root).isDir())return files;
    constexpr int fileLimit=5000;
    QDirIterator it(root,QDir::Files|QDir::NoSymLinks,QDirIterator::Subdirectories);
    while(it.hasNext() && files.size()<fileLimit) {
        const QFileInfo info(it.next());
        if(!suffixes.contains(info.suffix().toLower()))continue;
        files<<QDir::cleanPath(QDir::fromNativeSeparators(info.absoluteFilePath()));
    }
    std::sort(files.begin(),files.end(),[](const QString& a,const QString& b){
        const int byName=QFileInfo(a).completeBaseName().compare(QFileInfo(b).completeBaseName(),Qt::CaseInsensitive);
        return byName!=0?byName<0:a<b;});
    return files;
}
PlaylistStore::Result Shell::playlistEditAdd(const QString& id,const QStringList& paths,int* added) {
    const auto result=playlists_.addAll(id,paths,added);
    if(result==PlaylistStore::Result::Ok) {
        qInfo().noquote()<<"playlists: editor added"<<(added?*added:0)<<"of"<<paths.size()<<"to"<<id;
        refreshPlaylistPages();emit changed();
    }
    return result;
}
PlaylistStore::Result Shell::playlistEditMove(const QString& id,int from,int to) {
    const auto result=playlists_.moveItem(id,from,to);
    if(result==PlaylistStore::Result::Ok) {
        qInfo().noquote()<<"playlists: editor moved item"<<from<<"to"<<to<<"in"<<id;
        refreshPlaylistPages();emit changed();
    }
    return result;
}
PlaylistStore::Result Shell::playlistEditRemove(const QString& id,int index) {
    const auto result=playlists_.removeItem(id,index);
    if(result==PlaylistStore::Result::Ok) {
        qInfo().noquote()<<"playlists: editor removed item"<<index<<"from"<<id;
        refreshPlaylistPages();emit changed();
    }
    return result;
}
void Shell::showPlaylistResult(PlaylistStore::Result result) {
    if(result==PlaylistStore::Result::Ok)return;
    interactionAudio_.play(InteractionAudio::Cue::Error);
    showMessage(playlistResultText(result),MessageKind::Box);
}
QString Shell::playlistResultText(PlaylistStore::Result result) const {
    QString text;
    switch(result) {
    case PlaylistStore::Result::Ok:return {};
    case PlaylistStore::Result::DuplicateName:
        text=assets_.text("playlist_plugin","msg_error_same_name_cannot_use","This name is already in use.\nEnter another name.");break;
    case PlaylistStore::Result::TooManyPlaylists:
        text=assets_.text("playlist_plugin","msg_error_create_playlist_over","The maximum number of playlists that can be created has been reached.");break;
    case PlaylistStore::Result::TooManyItems:
        text=assets_.text("playlist_plugin","msg_error_add_content_over","The maximum number of content items that can be added has been reached.");break;
    case PlaylistStore::Result::AlreadyListed:text=tr("This item is already in the playlist.");break;
    case PlaylistStore::Result::InvalidName:text=tr("Enter a playlist name of 1 to 64 characters.");break;
    case PlaylistStore::Result::NotFound:text=tr("That playlist or item no longer exists.");break;
    case PlaylistStore::Result::WriteFailed:text=playlists_.error();break;
    }
    return text;
}
void Shell::renameUser(const QString& id,const QString& name) {
    // FUN_0008f5ec: a name another user already has raises msg_error_other_username_create_pls (TRACED); the
    // case-folded comparison is Profiles' own rule.
    const auto folded=name.trimmed().toCaseFolded();
    for(const auto& profile:profiles_.profiles())
        if(profile.id!=id && profile.name.toCaseFolded()==folded) {
            showMessage(assets_.text("explore_plugin_full","msg_error_other_username_create_pls",
                assets_.text("explore_plugin_full","msg_error_other_username_create_pls","The name you entered has already been used.\nEnter a different user name.")),MessageKind::Box);
            emit changed();
            return;
        }
    if(profiles_.rename(id,name))qInfo().noquote()<<"profiles: renamed"<<id;
}
void Shell::deleteUser(const QString& id) {
    // The user record first, then that user's settings; a refused record leaves the settings alone.
    if(!profiles_.remove(id))return;
    if(!PlaylistStore::forget(dataDirectory_,id))qWarning().noquote()<<"profiles: deleted"<<id<<"but its playlists file stays";
    if(!preferences_.forgetProfile(id))
        qWarning().noquote()<<"profiles: deleted"<<id<<"but its settings stay:"<<preferences_.error();
    else qInfo().noquote()<<"profiles: deleted"<<id<<"and its settings";
}
// ---- P4: avatar editing (user_plugin msg_icon_image_select) -------------------------------------------------------
// Evidence: user_plugin.prx, explore_plugin.prx, explore_category_user.prx and np_multisignin_plugin.prx (fw 4.93,
// decrypted) each carry the literal path /dev_flash/vsh/resource/explore/user/000.png, and that directory of the local
// dev_flash holds 000.png..026.png (27 pictures, 162x162 RGBA). Those are the firmware's local-user icons, so they are
// the choices here, read from dev_flash at run time. user_plugin's English table has msg_icon_image_select
// ("Select an image to use as an icon."), its prompt for choosing a picture; this build's equivalent is the
// "From a File" row, which lists the Windows Pictures folder. No RCO page lays the choice out (user_plugin's tree has
// page_create and page_create_dialog only; user_info_plugin's page_userinfo has no children), so the pages here are
// this build's ordinary row pages: INFERRED layout. The row labels "Icon", "Default", "Icon N" and "From a File" are
// this build's own; "User Name" is explore_plugin_full's msg_user_name.
QImage Shell::userIconImage(const Profile& profile) const {
    return profiles_.iconImage(profile,assets_.root());
}
void Shell::refreshUserInfoPages() {
    // Keep an open Information page in step with the record (a new icon, a rename from the name page).
    const auto users=profiles_.profiles();
    for(auto& page:pages_) {
        if(page.userInfoStep!=1)continue;
        const auto it=std::find_if(users.cbegin(),users.cend(),[&](const Profile& p){return p.id==page.userInfo;});
        if(it==users.cend())continue;
        page.title=it->name;
        const auto icon=userIconImage(*it);
        for(auto& row:page.entries) {
            row.artwork=icon;row.iconSized=!icon.isNull();
            if(row.action==Action::UserInfoName)row.fieldValue=it->name;
        }
    }
}
void Shell::openUserInfo(const QString& id) {
    const auto users=profiles_.profiles();
    const auto it=std::find_if(users.cbegin(),users.cend(),[&](const Profile& p){return p.id==id;});
    if(it==users.cend())return;
    Page page;page.title=it->name;page.userInfo=id;page.userInfoStep=1;
    auto icon=item("user-info:icon",QObject::tr("Icon"),"tex_Avatar_Default","explore_plugin_full",Action::UserInfoIcon,id);
    icon.detail=assets_.text("user_plugin","msg_icon_image_select","Select an image to use as an icon.");
    auto name=item("user-info:name",assets_.text("explore_plugin_full","msg_user_name","User Name"),"tex_Avatar_Default",
                   "explore_plugin_full",Action::UserInfoName,id);
    page.entries={icon,name};
    pages_.push_back(std::move(page));
    refreshUserInfoPages();
    qInfo().noquote()<<"profiles: information page"<<id<<"icon="<<(it->icon.isEmpty()?QStringLiteral("default"):it->icon);
    emit changed();
}
void Shell::openUserIcons(const QString& id) {
    const auto users=profiles_.profiles();
    const auto it=std::find_if(users.cbegin(),users.cend(),[&](const Profile& p){return p.id==id;});
    if(it==users.cend())return;
    Page page;page.title=QObject::tr("Icon");page.userInfo=id;page.userInfoStep=2;
    const auto current=QString(QChar(0x25cf));
    auto fallback=item("user-icon:default",QObject::tr("Default"),"tex_Avatar_Default","explore_plugin_full",Action::UserIconChoice,QString());
    if(it->icon.isEmpty())fallback.fieldValue=current;
    page.entries.push_back(fallback);
    const auto keys=Profiles::firmwareIcons(assets_.root());
    for(int i=0;i<keys.size();++i) {
        auto row=item("user-icon:"+keys[i],QObject::tr("Icon %1").arg(i+1),"tex_Avatar_Default","explore_plugin_full",
                      Action::UserIconChoice,keys[i]);
        row.artwork=Profiles::readIcon(Profiles::firmwareIconPath(assets_.root(),keys[i]));
        row.iconSized=true;
        if(row.artwork.isNull())continue; // a file that does not decode is not offered
        if(it->icon==keys[i])row.fieldValue=current;
        page.entries.push_back(std::move(row));
    }
    auto file=item("user-icon:file",QObject::tr("From a File"),"tex_Avatar_Default","explore_plugin_full",Action::UserIconFromFile,id);
    file.detail=assets_.text("user_plugin","msg_icon_image_select","Select an image to use as an icon.");
    if(it->icon==QStringLiteral("file")){file.artwork=userIconImage(*it);file.iconSized=!file.artwork.isNull();file.fieldValue=current;}
    page.entries.push_back(file);
    for(int i=0;i<page.entries.size();++i)if(page.entries[i].fieldValue==current)page.selection=i;
    qInfo().noquote()<<QStringLiteral("profiles: icon page user=%1 firmwareIcons=%2 current=%3")
        .arg(id).arg(keys.size()).arg(it->icon.isEmpty()?QStringLiteral("default"):it->icon);
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::openUserIconFiles(const QString& id) {
    // The user's Pictures folder (XMB_PICTURES_DIR overrides it for scripted runs), its top level and one level of
    // subfolders, at most 64 pictures by name. Each row is a bounded thumbnail decode, never the full picture.
    QString root=qEnvironmentVariable("XMB_PICTURES_DIR");
    if(root.isEmpty())root=QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString title=assets_.text("user_plugin","msg_icon_image_select","Select an image to use as an icon.");
    QStringList files;
    const QStringList filters{"*.png","*.jpg","*.jpeg","*.bmp","*.gif","*.webp"};
    const QDir base(root);
    constexpr int MaximumPictures=64;
    if(!root.isEmpty() && base.exists()) {
        for(const auto& name:base.entryList(filters,QDir::Files,QDir::Name|QDir::IgnoreCase))files<<base.filePath(name);
        for(const auto& sub:base.entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name|QDir::IgnoreCase)) {
            if(files.size()>=MaximumPictures)break;
            const QDir dir(base.filePath(sub));
            for(const auto& name:dir.entryList(filters,QDir::Files,QDir::Name|QDir::IgnoreCase))files<<dir.filePath(name);
        }
    }
    if(files.size()>MaximumPictures)files.resize(MaximumPictures);
    Page page;page.title=title;page.userInfo=id;page.userInfoStep=3;
    for(const auto& path:files) {
        const QFileInfo info(path);
        if(info.size()<=0 || info.size()>32ll*1024*1024)continue;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        reader.setAllocationLimit(256);
        const QSize size=reader.size();
        if(!size.isValid() || size.width()>8192 || size.height()>8192)continue;
        reader.setScaledSize(size.scaled(160,160,Qt::KeepAspectRatioByExpanding));
        const QImage thumb=reader.read();
        if(thumb.isNull())continue;
        const int side=std::min(thumb.width(),thumb.height());
        auto row=item("user-picture:"+path,info.fileName(),"tex_Avatar_Default","explore_plugin_full",Action::UserIconFile,path);
        row.artwork=thumb.copy((thumb.width()-side)/2,(thumb.height()-side)/2,side,side); // the square that will be kept
        row.iconSized=true;
        row.detail=QDir::toNativeSeparators(info.absolutePath());
        page.entries.push_back(std::move(row));
    }
    qInfo().noquote()<<QStringLiteral("profiles: picture page user=%1 folder=\"%2\" pictures=%3")
        .arg(id,QDir::toNativeSeparators(root)).arg(page.entries.size());
    if(page.entries.isEmpty()) {
        showMessage(title,assets_.text("explore_plugin_full","msg_error_no_image",QObject::tr("There are no images.")),MessageKind::Page);
        emit changed();
        return;
    }
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::chooseUserIcon(QString id,QString icon,QString picture) {
    const bool ok=picture.isEmpty()?profiles_.setIcon(id,icon):profiles_.importPicture(id,picture);
    if(!ok)return; // Profiles::failed already raised the store's reason
    qInfo().noquote()<<QStringLiteral("profiles: icon set user=%1 icon=%2%3").arg(id,icon.isEmpty()?QStringLiteral("default"):icon,
        picture.isEmpty()?QString():QStringLiteral(" from=\"%1\"").arg(QDir::toNativeSeparators(picture)));
    // Back to that user's Information page, which refreshUserInfoPages (through Profiles::changed) already updated.
    while(!pages_.isEmpty() && pages_.last().userInfoStep>1)pages_.removeLast();
    emit changed();
}
QString Shell::subtitleText(const Entry& entry) const {
    // The returned hunk from the render pass (audit/FIDELITY-SURFACES.md 14.10 A). A user-scoped row's second
    // line is the firmware's own scope marker, not the active user's name. Measured there: col-game-r00 (Vita,
    // focused), col-game-r03 (Saved Data (minis/PSP)) and col-game-r04 (Saved Data (PS3)) all read "*User" at
    // x 682..730, y 528..542, while the two system-wide rows (Game Data Utility, Memory Card Utility) carry
    // nothing in that slot. This build drew the active profile name there instead, so only the marker was
    // missing. [TRACED: which rows carry it, the string, the rect. FIT: none.] Trophy Collection is not one of
    // them: the 4.93 PSN column in RPCS3 draws it with no second line, focused or not (parity sweep 6b).
    static const QSet<QString> userScope{QStringLiteral("vita"),QStringLiteral("psp"),
                                         QStringLiteral("ps3")};
    if(userScope.contains(entry.id))return QStringLiteral("*User");
    // A Steam account row shows its login name and when Steam last used it: the row's title is the persona
    // name and the detail is the account's own record, which is what a switch decision needs.
    if(entry.action==Action::SteamAccountSwitch)return entry.detail;
    // A Download Management row shows its state and progress under the title, which is the one line the
    // page draws for every row (the row's own detail string). The information page carries the rest.
    if(entry.id.startsWith("download:"))return entry.detail;
    // A Continue Watching row shows its position, or why it cannot be played, in the same place.
    if(entry.id.startsWith("continue:"))return entry.detail;
    return {};
}
// ---- In-XMB Jellyfin sign-in (audit/JELLYFIN-NATIVE.md) -------------------------------------------------
// The one credential surface, and it is a page of the ordinary page/column model: rows are Entries, moves go
// through vertical()/activate()/back(), the column cross-fade and Back work unchanged, and no modal widget is
// created - so view.cpp's pollController never zeroes the pad while someone is signing in.
//
// Row set (the order audit/HTPC-IDEAS.md T1 asks for):
//   Server URL  Cross -> the XMB keyboard on the server this app was registered with
//   Username    Cross -> the XMB keyboard
//   Password    Cross -> the XMB keyboard, composing dots; the row itself draws dots
//   Sign In     sends Users/AuthenticateByName through JellyfinClient
//   Cancel      leaves the page and aborts a request that is still running
//
// Nothing is written to disk. The password is held in this process's memory while the page is up, cleared
// when the page closes, and never appears in a row, a log line or the capture sidecar; the only trace is
// "value masked" plus the field that changed.
namespace {
// The password's on-row and on-keyboard rendering: one bullet per character, never the characters.
QString maskedValue(const QString& value) { return QString(value.size(),QChar(0x2022)); }
}
bool Shell::jellyfinSignInOpen() const {
    for(const auto& page:pages_)if(page.signIn)return true;
    return false;
}
QString Shell::jellyfinSignInState() const {
    if(!jellyfinSignInOpen())return {};
    if(jellyfinSigningIn_)return QStringLiteral("signingIn");
    return signInError_.isEmpty()?QStringLiteral("idle"):QStringLiteral("failed");
}
QString Shell::pageKind() const {
    if(pages_.isEmpty())return QStringLiteral("root");
    const auto& page=pages_.last();
    if(!page.entries.isEmpty() && page.entries.first().id.startsWith("savedata:"))return QStringLiteral("saveData");
    if(page.signIn)return QStringLiteral("jellyfinSignIn");
    if(page.addGame)return QStringLiteral("addGame");
    if(page.steamAccounts)return QStringLiteral("steamAccounts");
    if(page.jellyfin && !page.jellyfinMusic.isEmpty())return QStringLiteral("jellyfinMusic");
    if(page.jellyfin)return page.jellyfinViews?QStringLiteral("jellyfinViews"):page.jellyfinSearch?QStringLiteral("jellyfinSearch"):QStringLiteral("jellyfinFolder");
    if(!releaseJobDetailId().isEmpty())return QStringLiteral("releaseJob");
    if(page.downloads)return QStringLiteral("downloads");
    if(page.continuePage)return QStringLiteral("continueWatching");
    if(!page.directory.isEmpty())return QStringLiteral("folder");
    return QStringLiteral("page");
}
QString Shell::focusedRowId() const {
    const auto& rows=entries();
    if(rows.isEmpty())return {};
    return rows.value(std::clamp(selection(),0,int(rows.size())-1)).id;
}
QString Shell::focusedBackgroundPath() {
    const auto& rows=entries();
    if(rows.isEmpty())return {};
    const auto& entry=rows.value(std::clamp(selection(),0,int(rows.size())-1));
    if(!entry.backgroundPath.isEmpty())return entry.backgroundPath;
    if(entry.id.startsWith(QStringLiteral("custom:"))) {
        const QString appId=entry.id.mid(7);
        // Real manifest art > RAWG > the Steam store match's hero (else its header) > the manager's generated card.
        for(const auto& app:contentApps_)if(app.id==appId && !app.artwork.isEmpty() && !fetchableApps_.contains(appId))return app.artwork;
        if(const auto rawg=rawgArtworkPaths_.value(entry.id);!rawg.isEmpty())return rawg;
        if(const auto hero=importedHeroPaths_.value(entry.id);!hero.isEmpty())return hero;
        if(const auto header=importedArtPaths_.value(entry.id);!header.isEmpty())return header;
        for(const auto& app:contentApps_)if(app.id==appId)return app.artwork;
        return {};
    }
    if(!entry.id.startsWith(QStringLiteral("steam:")))return {};
    const QString appId=entry.id.mid(6);
    const auto override=steamArtworkOverride(dataDirectory_,appId);
    if(!override.background.isEmpty())return override.background;
    // Steam's own 3840-wide hero (library_hero_2x) beats the 1920-wide one in its library cache: the backdrop fills a
    // 1080p screen from a 620-px-tall picture, so the 1920 one is stretched 1.7x and looks soft. Asked for once per
    // title and kept in the XMB cache; titles Steam has no 2x for keep what they had.
    const QString cached=SteamArtwork::heroCachePath(QDir(dataDirectory_).filePath(QStringLiteral("cache/steam")),appId);
    if(qEnvironmentVariable("XMB_STEAM_ARTWORK")!="0" && !diagnostics::safeMode())steamArtwork_->requestHero(appId);
    if(QFileInfo::exists(cached)) {
        static QHash<QString,bool> wideMemo;
        const QString key=cached+QLatin1Char('|')+QString::number(QFileInfo(cached).size());
        auto it=wideMemo.find(key);
        if(it==wideMemo.end())it=wideMemo.insert(key,QImageReader(cached).size().width()>=3000);
        if(it.value())return cached;
    }
    for(const auto& game:steamInstalled_.games)
        if(game.appId==appId && !game.backgroundArtwork.isEmpty())return game.backgroundArtwork;
    if(const auto rawg=rawgArtworkPaths_.value(entry.id);!rawg.isEmpty())return rawg;
    if(QFileInfo::exists(cached))return cached;
    return {};
}
void Shell::openJellyfinSignInPage(QUrl server) {
    if(jellyfinSignInOpen()){refreshJellyfinSignInPage();emit changed();return;}
    signInServer_=server.toString();
    signInUser_.clear();
    signInPassword_.fill(QChar(0));signInPassword_.clear();
    signInError_.clear();status_.clear();
    // The opt-in shows what is actually on disk: a record exists only after an accepted sign-in with
    // the row turned on, so its presence is the remembered choice.
    signInRemember_=jellyfinRemembered();
    Page page;page.title=jellyfinServiceTitle_.isEmpty()?QObject::tr("Jellyfin"):jellyfinServiceTitle_;
    page.signIn=true;
    // Focus starts on Username, not on the server line: the address came from the registration and is usually
    // already right, so the first Cross is the one the couch actually needs.
    page.selection=1;
    pages_.push_back(std::move(page));
    refreshJellyfinSignInPage();
    qInfo().noquote()<<"jellyfin: sign-in page opened rows= Server URL|Username|Password|Stay Signed In|Sign In|Cancel focus= Username";
    emit changed();
}
void Shell::refreshJellyfinSignInPage() {
    int index=-1;
    for(int i=0;i<pages_.size();++i)if(pages_[i].signIn){index=i;break;}
    if(index<0)return;
    auto& page=pages_[index];
    const QString focused=page.entries.isEmpty()?QString{}:page.entries.value(page.selection).id;
    page.entries.clear();
    // A field is drawn like a settings row: the same small round bullet, the label, and the value on the right
    // (Entry::fieldValue). `key` is the Entry::value the activate() branch reads; `shown` is what that value
    // looks like on screen, which for the password is one dot per character.
    const auto field=[&](const QString& id,const QString& title,const QString& key,const QString& help,
                         const QString& shown) {
        auto e=item(id,title,"23n","qgl/icontex",Action::JellyfinSignInField,key);
        e.detail=help;e.fieldValue=shown;page.entries.push_back(std::move(e));
    };
    field(QStringLiteral("jellyfin-signin:server"),QObject::tr("Server URL"),QStringLiteral("server"),
        QObject::tr("Cross to type the server address this app was registered with."),signInServer_);
    field(QStringLiteral("jellyfin-signin:username"),QObject::tr("Username"),QStringLiteral("username"),
        QObject::tr("Cross to type your Jellyfin user name."),signInUser_);
    field(QStringLiteral("jellyfin-signin:password"),assets_.text("sysconf_plugin","msg_tool_password",QObject::tr("Password")),QStringLiteral("password"),
        QObject::tr("Cross to type your password. It is shown as dots."),maskedValue(signInPassword_));
    {
        // The explicit opt-in. It is a row like every other one, so the pad reaches it; the value on the
        // right is the current choice, and Cross flips it.
        auto e=item(QStringLiteral("jellyfin-signin:remember"),QObject::tr("Stay Signed In"),"23n","qgl/icontex",
            Action::JellyfinSignInRemember);
        e.fieldValue=signInRemember_?QObject::tr("On"):QObject::tr("Off");
        e.detail=QObject::tr("Cross to turn this on: an accepted sign-in then stores the session on this PC, protected for this Windows user.");
        page.entries.push_back(std::move(e));
    }
    {
        auto e=item(QStringLiteral("jellyfin-signin:submit"),assets_.text("explore_plugin_full","msg_signin",QObject::tr("Sign In")),"tex_Sign_In","explore_plugin_full",
            Action::JellyfinSignInSubmit);
        // One place carries the outcome: the page's own status line (drawn under the rows), where the loading
        // line already lives. The focused row keeps its static help, so a failure is stated once, in full.
        e.detail=QObject::tr("Sends the sign-in request to this server.");
        page.entries.push_back(std::move(e));
    }
    {
        auto e=item(QStringLiteral("jellyfin-signin:cancel"),assets_.text("explore_plugin_full","msg_cancel",QObject::tr("Cancel")),"23n","qgl/icontex",
            Action::JellyfinSignInCancel);
        e.detail=QObject::tr("Leaves sign-in and cancels a request that is still running.");
        page.entries.push_back(std::move(e));
    }
    if(!focused.isEmpty())for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==focused){page.selection=i;break;}
    page.selection=std::clamp(page.selection,0,std::max(0,int(page.entries.size())-1));
}
void Shell::setJellyfinSignInField(const QString& field,const QString& value) {
    if(field.startsWith(QStringLiteral("seerr:"))){seerrField(field,value);return;}
    if(field.startsWith(QStringLiteral("steamcmd:"))){steamCmdField(field,value);return;}   // the password and the Steam Guard code go straight to a zeroed Secret
    if(field==QStringLiteral("wifi:passphrase")){setWifiPassphrase(value);return;}   // masked: never logged
    if(field==QStringLiteral("jfsetup:address")){setJellyfinSetupAddress(value);return;}
    if(field.startsWith(QStringLiteral("apikey:"))){setApiKeyFromField(field.mid(7),value);return;}   // masked: handled without logging or echoing the value
    if(field==QStringLiteral("debrid:token")){saveDebridToken(value);return;}
    if(field==QStringLiteral("flaresolverr:url")){saveFlareSolverrUrl(value);return;}
    if(field.startsWith(QStringLiteral("game:search:"))){runGameSearch(value,field.mid(12));return;}
    if(field.startsWith(QStringLiteral("addgame:"))){setAddGameField(field.mid(8),value);return;}   // Add a Game's name and artwork fields
    if(field==QStringLiteral("release:url")) {
        QString raw=value.trimmed();
        if(!raw.isEmpty()) {
            // A pasted local path (C:\... or \\server\...) imports the file directly - how a
            // Cloudflare-protected source gets in after the user downloads it in a browser.
            const bool isLocal=(raw.size()>=3 && raw[1]==QLatin1Char(':') && (raw[2]==QLatin1Char('\\') || raw[2]==QLatin1Char('/'))) || raw.startsWith(QStringLiteral("\\\\"));
            QUrl url=isLocal?QUrl::fromLocalFile(raw):QUrl(raw,QUrl::StrictMode);
            if(!isLocal && url.scheme().isEmpty())url=QUrl(QStringLiteral("https://")+raw,QUrl::StrictMode);
            refreshReleaseSources(url);
        }
        return;
    }
    if(field.startsWith(QStringLiteral("setup:"))){setupText(field,value);return;}   // D8: the setup pages type a folder path on the same keyboard
    // The one field-edit signal also carries the Jellyfin search term: the row that asks for it sends
    // the key "search", and the accepted text opens a result page. It is not a credential field, so it
    // is kept (for the next keyboard prefill) but only its length is logged.
    if(field==QStringLiteral("steamstore:search")) {
        const QString term=value.trimmed();
        if(term.isEmpty())return;
        steamStoreSearchTerm_=term;
        qInfo().noquote()<<"steam store: search term accepted ("<<term.size()<<" character(s))";
        steamStore_.search(term);
        return;
    }
    if(field.startsWith(QStringLiteral("steam:new-collection:"))) {
        const QString key=field.mid(21).trimmed();
        const QString colName=value.trimmed().left(120);
        if(key.isEmpty() || colName.isEmpty())return;
        if(colName.compare(QStringLiteral("Favorites"),Qt::CaseInsensitive)==0) {
            steamOverlay_.favorites.insert(key);
        } else {
            QStringList list=steamOverlay_.customCollections.value(colName);
            if(!list.contains(key))list.append(key);
            steamOverlay_.customCollections.insert(colName,list);
        }
        saveSteamUserOverlay(dataDirectory_,steamOverlay_);
        applySteamOverlayAndRebuild();
        notify(colName,tr("Collection updated"),QStringLiteral("tex_notification_info"),false);
        emit changed();
        return;
    }
    if(field.startsWith(QStringLiteral("steam:launch-options:"))) {
        const QString key=field.mid(21).trimmed();
        if(key.isEmpty())return;
        const QString args=value.trimmed().left(1024);
        if(args.isEmpty())steamOverlay_.launchOptions.remove(key);
        else steamOverlay_.launchOptions.insert(key,args);
        saveSteamUserOverlay(dataDirectory_,steamOverlay_);
        notify(tr("Launch Options"),args.isEmpty()?tr("Cleared custom launch options"):args,QStringLiteral("tex_notification_info"),false);
        emit changed();
        return;
    }
    if(field==QStringLiteral("musicsearch")){openJellyfinMusicSearch(value);return;}
    if(field==QStringLiteral("search")) {
        const QString term=value.trimmed();
        if(term.isEmpty())return;
        jellyfinSearchTerm_=term;
        qInfo().noquote()<<"jellyfin: search term accepted ("<<term.size()<<" character(s))";
        openJellyfinSearch(term);
        return;
    }
    if(!jellyfinSignInOpen())return;
    if(field=="server")signInServer_=value;
    else if(field=="username")signInUser_=value;
    else if(field=="password")signInPassword_=value;
    else return;
    signInError_.clear();status_.clear();
    // The field and the number of characters only: the value itself never reaches the log.
    qInfo().noquote()<<QString("jellyfin: sign-in field %1 set to %2 character(s), value masked (not logged)")
        .arg(field).arg(value.size());
    refreshJellyfinSignInPage();emit changed();
}
void Shell::submitJellyfinSignIn() {
    if(!jellyfinSignInOpen())return;
    if(jellyfinSigningIn_){qInfo()<<"jellyfin: sign-in ignored, a request is already in flight";return;}
    signInError_.clear();status_=QObject::tr("Signing in to Jellyfin...");
    // No credentials here either: the server, and whether a user name and a password were supplied.
    qInfo().noquote()<<QString("jellyfin: sign-in request to %1 (username %2, password %3, stay signed in %4; values masked)")
        .arg(signInServer_,signInUser_.isEmpty()?QStringLiteral("empty"):QStringLiteral("set"),
             signInPassword_.isEmpty()?QStringLiteral("empty"):QStringLiteral("set"),
             signInRemember_?QStringLiteral("on"):QStringLiteral("off"));
    authenticateJellyfin(QUrl(signInServer_.trimmed(),QUrl::StrictMode),signInUser_,signInPassword_);
    refreshJellyfinSignInPage();emit changed();
}
void Shell::cancelJellyfinSignInPage() {
    if(!jellyfinSignInOpen() && !jellyfinSigningIn_)return;
    qInfo().noquote()<<(jellyfinSigningIn_?"jellyfin: sign-in cancelled, the request in flight is aborted"
                                            :"jellyfin: sign-in cancelled");
    // cancelJellyfinSignIn() drops jellyfinSigningIn_, bumps the client's generation (which invalidates the
    // reply) and signs the client out, so a late answer cannot land on the page the user has left.
    cancelJellyfinSignIn();
    status_.clear();signInError_.clear();
    closeJellyfinSignInPage();
    emit changed();
}
void Shell::closeJellyfinSignInPage() {
    signInPassword_.fill(QChar(0));signInPassword_.clear();
    signInError_.clear();
    for(int i=pages_.size()-1;i>=0;--i)if(pages_[i].signIn){pages_.removeAt(i);break;}
}
}

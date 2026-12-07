// Spotify in the Music column (audit/SPOTIFY.md). Pages are ordinary XMB pages of rows; nothing here draws.
//
//   Music > Spotify            not configured: one row whose page says how to set the client id
//                              signed out:     "Sign In with Spotify" (opens the browser), and the redirect URI
//                              signed in:      Now Playing, Liked Songs, the user's playlists, Sign Out
//   a playlist / Liked Songs   its tracks; Cross plays from that track on a Spotify Connect device
//   playlist row Triangle      Play (from the start, shuffle off) / Shuffle Play (random start, shuffle on) / Open
//   Play on                    shown only when several devices are available and none is active
//
// Playback is Spotify's: this app sends the command and Spotify plays on the chosen device. Every refusal
// (Premium required, no device, a playlist the API keeps closed) is shown with Spotify's own reason.
#include "shell.h"
#include "diagnostics.h"
#include "assets.h"
#include "glyphs.h"
#include "service_icons.h"
#include "media_controls.h"
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <QRandomGenerator>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace xmb {
namespace {
Entry spotifyRow(QString id,QString title,Action action,QString value={},QString detail={}) {
    Entry entry;entry.id=std::move(id);entry.title=std::move(title);entry.action=action;entry.value=std::move(value);
    entry.detail=std::move(detail);entry.container=QStringLiteral("explore_plugin_full");entry.texture=QStringLiteral("item_tex_plain_folder");
    entry.source=QStringLiteral("native");
    return entry;
}
Entry withIcon(Entry entry,const QImage& icon) { entry.artwork=icon;entry.iconSized=true;return entry; }

// The Spotify desktop app is this PC's Connect speaker. The classic installer puts it in %APPDATA%\Spotify; the
// Microsoft Store build has no fixed path and is started through its spotify: URI instead.
QString spotifyDesktopExe() {
    const QString path=QDir(qEnvironmentVariable("APPDATA")).filePath(QStringLiteral("Spotify/Spotify.exe"));
    return QFileInfo(path).isFile()?path:QString();
}
bool spotifyDesktopRunning() {
#ifdef _WIN32
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);
    bool found=false;
    for(BOOL ok=Process32FirstW(snap,&entry);ok && !found;ok=Process32NextW(snap,&entry))
        found=_wcsicmp(entry.szExeFile,L"Spotify.exe")==0;
    CloseHandle(snap);
    return found;
#else
    return false;
#endif
}
QString thisPcDetail(int state) {
    switch(state) {
    case 1:return QObject::tr("Ready: your phone and other devices can play to it");
    case 2:return QObject::tr("Spotify is not running on this PC. Cross starts it");
    case 3:return QObject::tr("Spotify here is not on your account's device list: signed in to another account, or still connecting");
    default:return QObject::tr("Checking...");
    }
}

QString nowPlayingText(const SpotifyNowPlaying& state) {
    if(state.track.isEmpty())return QObject::tr("Nothing is playing on Spotify.");
    QString text=state.track;
    if(!state.artists.isEmpty())text+=QStringLiteral(" - ")+state.artists;
    text+=QStringLiteral(" - ")+(state.playing?QObject::tr("playing"):QObject::tr("paused"));
    if(!state.device.isEmpty())text+=QObject::tr(" on %1").arg(state.device);
    return text;
}
}

void Shell::initSpotify() {
    // Playback is usually started on a phone or the desktop app, not here, so Now Playing is read again every 5 s while a
    // Spotify page is open instead of only when the page opens.
    connect(&spotifyPoll_,&QTimer::timeout,this,[this]{
        if(!spotify_.signedIn() || diagnostics::safeMode())return;
        if(!std::any_of(pages_.cbegin(),pages_.cend(),[](const Page& p){return !p.spotify.isEmpty();}))return;
        spotify_.nowPlaying();
        if(++spotifyPollTicks_%6==0)probeSpotifyThisPc();   // the device list every 30 s
    });
    spotifyPoll_.start(5000);
    spotify_.configure(dataDirectory_);
    spotify_.setSessionStore(QDir(dataDirectory_).filePath("spotify/session.bin"));
    spotify_.setImageCache(QDir(dataDirectory_).filePath("spotify/images"));
    // The Music column's Spotify row wears Spotify's mark instead of a folder.
    for(auto& category:categories_)if(category.id==QLatin1String("music"))
        for(auto& entry:category.entries)if(entry.action==Action::SpotifyApp){entry.artwork=serviceIcons::spotify();entry.iconSized=true;}
    connect(&spotify_,&SpotifyClient::imageReady,this,[this](const QString& url,const QImage& image){
        QImage square;
        if(!image.isNull()) {
            const int side=std::min(image.width(),image.height());
            square=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side)
                       .scaled(192,192,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        if(spotifyArt_.size()>=600){spotifyArt_.clear();spotifyArtRequested_.clear();}
        spotifyArt_.insert(url,square);   // a null image is remembered too, so a failed cover is not refetched
        applySpotifyArt();emit changed();
    });
    if(spotify_.configured() && !diagnostics::safeMode())spotify_.restoreSession();   // D6: no network in safe mode
    connect(&spotify_,&SpotifyClient::signedInChanged,this,[this]{
        // A sign-in that finished while the Spotify page is open fills it now.
        const bool rootOpen=std::any_of(pages_.begin(),pages_.end(),[](const Page& p){return p.spotify==QLatin1String("root");});
        if(spotify_.signedIn() && rootOpen && spotifyPlaylists_.isEmpty() && !spotifyPlaylistsRequest_) {
            spotifyPlaylistsRequest_=spotify_.playlists();
            spotify_.nowPlaying();
            probeSpotifyThisPc();
        }
        if(!spotify_.signedIn()){spotifyPlaylists_.clear();spotifyNowPlaying_={};spotifyThisPcId_.clear();spotifyThisPcState_=0;}
        refreshSpotifyRoot();emit changed();
    });
    connect(&spotify_,&SpotifyClient::failed,this,[this](quint64 request,const QString& message){
        // A failure of the page being loaded, of a play, or of the sign-in itself is shown; a failed background
        // refresh (Now Playing) only logs, so it never interrupts browsing.
        if(request!=0 && request!=spotifyRequest_ && request!=spotifyDevicesRequest_ && request!=spotifyCommandRequest_)return;
        if(request==spotifyRequest_)spotifyRequest_=0;
        if(request==spotifyDevicesRequest_)spotifyDevicesRequest_=0;
        if(request==spotifyCommandRequest_){spotifyCommandRequest_=0;spotifyAfterPlayShuffle_=-1;}
        loading_=false;status_.clear();
        showMessage(message,MessageKind::Page);
        emit changed();
    });
    connect(&spotify_,&SpotifyClient::playlistsReady,this,[this](quint64 request,const QVector<SpotifyPlaylist>& lists){
        if(request!=spotifyPlaylistsRequest_)return;
        spotifyPlaylistsRequest_=0;spotifyPlaylists_=lists;
        qInfo().noquote()<<"spotify:"<<lists.size()<<"playlist(s)";
        refreshSpotifyRoot();emit changed();
    });
    connect(&spotify_,&SpotifyClient::nowPlayingReady,this,[this](quint64,const SpotifyNowPlaying& state){
        // The 5 s poll lands here too: rebuild and repaint only when what is shown changes (track, state, device, cover).
        const auto& old=spotifyNowPlaying_;
        const bool same=old.track==state.track && old.artists==state.artists && old.playing==state.playing
                        && old.device==state.device && old.image==state.image;
        spotifyNowPlaying_=state;
        if(same)return;
        qInfo().noquote()<<"spotify: now playing"<<(state.track.isEmpty()?QStringLiteral("(nothing)")
            :QStringLiteral("%1 (%2) on %3").arg(state.track,state.playing?QStringLiteral("playing"):QStringLiteral("paused"),
                                                state.device.isEmpty()?QStringLiteral("(no device)"):state.device));
        refreshSpotifyRoot();emit changed();
    });
    connect(&spotify_,&SpotifyClient::tracksReady,this,[this](quint64 request,const QVector<SpotifyTrack>& tracks){
        if(request!=spotifyRequest_)return;
        spotifyRequest_=0;loading_=false;status_.clear();
        if(pages_.isEmpty() || !pages_.last().spotify.startsWith(QLatin1String("list:")))return;
        auto& page=pages_.last();
        page.entries.clear();
        for(int i=0;i<tracks.size();++i) {
            const auto& track=tracks[i];
            QStringList detail;
            if(!track.artists.isEmpty())detail<<track.artists;
            if(!track.album.isEmpty())detail<<track.album;
            if(track.durationMs>0)detail<<MediaControls::formatTime(track.durationMs);
            auto row=spotifyRow(QStringLiteral("spotify:track:%1").arg(i),track.name,Action::SpotifyTrack,track.uri,detail.join(QStringLiteral(" - ")));
            row.texture=QStringLiteral("music_tex_album_pic");row.artworkUrl=track.image;row.iconSized=true;
            if(!track.playable) {
                row.action=Action::Unavailable;row.disabled=true;
                row.detail=QObject::tr("Not playable on Spotify here (a local file or not available in this market).");
            }
            page.entries.push_back(std::move(row));
        }
        qInfo().noquote()<<"spotify:"<<page.title<<"with"<<tracks.size()<<"track(s)";
        applySpotifyArt();
        if(page.entries.isEmpty()) {
            pages_.removeLast();
            showMessage(assets_.text("explore_plugin_full","msg_error_no_content","There are no content items."),MessageKind::Inline);
        }
        emit changed();
    });
    connect(&spotify_,&SpotifyClient::devicesReady,this,[this](quint64 request,const QVector<SpotifyDevice>& devices){
        if(request!=0 && request==spotifyDeviceProbe_) {
            // This PC's own Spotify: a Computer device named after this machine (Spotify's default device name).
            spotifyDeviceProbe_=0;
            const QString host=QSysInfo::machineHostName();
            QStringList seen;
            QString id;
            for(const auto& device:devices) {
                seen<<QStringLiteral("%1 [%2%3]").arg(device.name,device.type,device.active?QStringLiteral(", active"):QString());
                if(device.type.compare(QLatin1String("Computer"),Qt::CaseInsensitive)==0
                   && device.name.compare(host,Qt::CaseInsensitive)==0)id=device.id;
            }
            const bool running=spotifyDesktopRunning();
            const int state=!id.isEmpty()?1:running?3:2;
            if(state!=spotifyThisPcState_ || id!=spotifyThisPcId_)
                qInfo().noquote()<<QStringLiteral("spotify: this PC (%1) %2; account devices: %3").arg(host,
                    state==1?QStringLiteral("listed"):state==2?QStringLiteral("app not running"):QStringLiteral("app running, not listed"),
                    seen.isEmpty()?QStringLiteral("none"):seen.join(QStringLiteral("; ")));
            const bool changedState=state!=spotifyThisPcState_;
            spotifyThisPcId_=id;spotifyThisPcState_=state;
            if(changedState){refreshSpotifyRoot();emit changed();}
            return;
        }
        if(request!=spotifyDevicesRequest_)return;
        spotifyDevicesRequest_=0;loading_=false;status_.clear();
        QVector<SpotifyDevice> usable;
        for(const auto& device:devices)if(!device.restricted && !device.id.isEmpty())usable.push_back(device);
        qInfo().noquote()<<"spotify:"<<devices.size()<<"device(s),"<<usable.size()<<"usable";
        if(usable.isEmpty()) {
            showMessage(QObject::tr("No Spotify device is available. Open Spotify on this PC, a phone or a speaker, then try again."),MessageKind::Page);
            emit changed();return;
        }
        // The active device, else the only one; with several and none active, the user chooses.
        const auto active=std::find_if(usable.begin(),usable.end(),[](const SpotifyDevice& d){return d.active;});
        if(active!=usable.end()){spotifyPlayOn(active->id,active->name);return;}
        if(usable.size()==1){spotifyPlayOn(usable.first().id,usable.first().name);return;}
        if(pages_.size()>=32)return;
        Page page;page.title=QObject::tr("Play on");page.spotify=QStringLiteral("devices");
        for(const auto& device:usable) {
            // Some Connect devices report only an id as their name; show what they are instead.
            static const QRegularExpression idLike(QStringLiteral("^[0-9a-f]{24,}$"));
            const QString name=idLike.match(device.name).hasMatch()?QObject::tr("Unnamed %1").arg(device.type.isEmpty()?QObject::tr("device"):device.type.toLower()):device.name;
            page.entries.push_back(withIcon(spotifyRow(QStringLiteral("spotify:device:")+device.id,name,Action::SpotifyDevice,device.id,device.type),glyphs::device(device.type)));
        }
        pages_.push_back(std::move(page));
        emit changed();
    });
    connect(&spotify_,&SpotifyClient::commandDone,this,[this](quint64 request){
        if(request!=spotifyCommandRequest_)return;
        spotifyCommandRequest_=0;
        if(spotifyAfterPlayShuffle_>=0) {
            // Shuffle goes to the device the play went to, a moment after Spotify accepted the play: sent at
            // once, Spotify answers NO_ACTIVE_DEVICE while the transfer settles (measured on a real account).
            // Its result is not tracked, so a refusal only logs; the music is already playing.
            const bool on=spotifyAfterPlayShuffle_==1;const QString device=spotifyPlayDevice_;
            spotifyAfterPlayShuffle_=-1;
            QTimer::singleShot(1000,this,[this,on,device]{if(spotify_.signedIn())spotify_.shuffle(device,on);});
        }
        if(!spotifyCommandNote_.isEmpty())notify(spotifyCommandNote_,spotifyCommandDetail_);
        spotifyCommandNote_.clear();spotifyCommandDetail_.clear();
        // Spotify applies the command asynchronously; read the player back a moment later for Now Playing.
        QTimer::singleShot(1200,this,[this]{if(spotify_.signedIn())spotify_.nowPlaying();});
        emit changed();
    });
}

QVector<Entry> Shell::spotifyRootRows() {
    QVector<Entry> rows;
    if(!spotify_.configured()) {
        rows.push_back(withIcon(spotifyRow(QStringLiteral("spotify:setup"),QObject::tr("Set Up Spotify"),Action::Information,
            spotify_.configurationError().isEmpty()?QObject::tr("Spotify is not set up yet."):spotify_.configurationError(),
            QObject::tr("Needs a Spotify client id")),serviceIcons::spotify()));
        return rows;
    }
    if(!spotify_.signedIn()) {
        rows.push_back(withIcon(spotifyRow(QStringLiteral("spotify:signin"),QObject::tr("Sign In with Spotify"),Action::SpotifySignIn,{},
            QObject::tr("Opens Spotify's sign-in in the browser; it returns to %1.").arg(spotify_.redirectUri())),serviceIcons::spotify()));
        return rows;
    }
    // Now Playing wears the playing track's cover once it is fetched, Spotify's mark until then.
    auto now=withIcon(spotifyRow(QStringLiteral("spotify:now"),QObject::tr("Now Playing"),Action::SpotifyNowPlaying,{},nowPlayingText(spotifyNowPlaying_)),serviceIcons::spotify());
    now.artworkUrl=spotifyNowPlaying_.image;
    rows.push_back(std::move(now));
    rows.push_back(withIcon(spotifyRow(QStringLiteral("spotify:this-pc"),QObject::tr("This PC"),Action::SpotifyDevice,
        QStringLiteral("this-pc"),thisPcDetail(spotifyThisPcState_)),glyphs::device(QStringLiteral("Computer"))));
    rows.push_back(withIcon(spotifyRow(QStringLiteral("spotify:liked"),QObject::tr("Liked Songs"),Action::SpotifyLiked,{},QObject::tr("Your saved tracks")),glyphs::likedSongs()));
    for(const auto& playlist:spotifyPlaylists_) {
        auto row=spotifyRow(QStringLiteral("spotify:playlist:")+playlist.id,playlist.name,Action::SpotifyPlaylist,playlist.id,
            QObject::tr("%1 tracks").arg(playlist.tracks)+(playlist.owner.isEmpty()?QString():QStringLiteral(" - ")+playlist.owner));
        row.setting=playlist.uri;
        row.texture=QStringLiteral("tex_playlist");row.container=QStringLiteral("explore_category_music");
        row.artworkUrl=playlist.image;row.iconSized=true;
        rows.push_back(std::move(row));
    }
    QString who=spotify_.displayName();
    if(!spotify_.product().isEmpty())who+=(who.isEmpty()?QString():QStringLiteral(" - "))+spotify_.product();
    rows.push_back(withIcon(spotifyRow(QStringLiteral("spotify:signout"),QObject::tr("Sign Out of Spotify"),Action::SpotifySignOut,{},who),glyphs::signOut()));
    return rows;
}

void Shell::refreshSpotifyRoot() {
    for(auto& page:pages_) {
        if(page.spotify!=QLatin1String("root"))continue;
        const QString focused=page.entries.value(page.selection).id;
        page.entries=spotifyRootRows();
        page.selection=0;
        for(int i=0;i<page.entries.size();++i)if(page.entries[i].id==focused){page.selection=i;break;}
    }
    applySpotifyArt();
}

void Shell::applySpotifyArt() {
    // Covers already fetched go on their rows; the rest are asked for once (at most 300 per page at a time).
    for(auto& page:pages_) {
        if(page.spotify.isEmpty())continue;
        int asked=0;
        for(auto& entry:page.entries) {
            if(entry.artworkUrl.isEmpty())continue;
            const auto found=spotifyArt_.constFind(entry.artworkUrl);
            if(found!=spotifyArt_.cend()){if(!found->isNull())entry.artwork=*found;continue;}
            if(spotifyArtRequested_.contains(entry.artworkUrl) || asked>=300)continue;
            spotifyArtRequested_.insert(entry.artworkUrl);++asked;
            spotify_.fetchImage(entry.artworkUrl);
        }
    }
}

void Shell::openSpotify() {
    if(pages_.size()>=32){showMessage(QObject::tr("The maximum folder depth has been reached."),MessageKind::Page);return;}
    Page page;page.title=QStringLiteral("Spotify");page.spotify=QStringLiteral("root");page.entries=spotifyRootRows();
    pages_.push_back(std::move(page));
    applySpotifyArt();
    if(spotify_.signedIn()) {
        spotifyPlaylistsRequest_=spotify_.playlists();
        spotify_.nowPlaying();
        probeSpotifyThisPc();
    }
    qInfo().noquote()<<"spotify: page opened;"<<(spotify_.configured()?(spotify_.signedIn()?"signed in":"signed out"):"not configured");
}

void Shell::openSpotifyList(const QString& kind,const QString& id,const QString& title,const QString& contextUri) {
    if(pages_.size()>=32){showMessage(QObject::tr("The maximum folder depth has been reached."),MessageKind::Page);return;}
    Page page;page.title=title;page.spotify=QStringLiteral("list:")+kind;page.spotifyContext=contextUri;
    pages_.push_back(std::move(page));
    loading_=true;status_=QObject::tr("Reading from Spotify...");
    spotifyRequest_=kind==QLatin1String("liked")?spotify_.likedTracks():spotify_.playlistTracks(id);
}

void Shell::startSpotifyPlay(const Entry& entry) {
    if(pages_.isEmpty())return;
    const auto& page=pages_.last();
    spotifyPendingContext_.clear();spotifyPendingOffset_.clear();spotifyPendingUris_.clear();
    spotifyPendingPosition_=-1;spotifyPendingShuffle_=-1;
    if(!page.spotifyContext.isEmpty()) {
        // A playlist plays as its own context from the chosen track, so Spotify continues through it.
        spotifyPendingContext_=page.spotifyContext;spotifyPendingOffset_=entry.value;
    } else {
        // Liked Songs has no context URI: the queue is the chosen track and the playable ones after it (max 100).
        bool from=false;
        for(const auto& row:page.entries) {
            if(row.id==entry.id)from=true;
            if(from && row.action==Action::SpotifyTrack)spotifyPendingUris_<<row.value;
            if(spotifyPendingUris_.size()>=100)break;
        }
    }
    spotifyPendingTitle_=entry.title;
    loading_=true;status_=QObject::tr("Finding a Spotify device...");
    spotifyDevicesRequest_=spotify_.devices();
}

void Shell::startSpotifyPlaylist(const Entry& entry,bool shuffle) {
    // Play: the playlist from its first track, shuffle off. Shuffle Play: from a random track, shuffle on.
    const auto playlist=std::find_if(spotifyPlaylists_.begin(),spotifyPlaylists_.end(),[&](const SpotifyPlaylist& p){return p.id==entry.value;});
    if(playlist==spotifyPlaylists_.end() || playlist->uri.isEmpty())return;
    spotifyPendingContext_=playlist->uri;spotifyPendingOffset_.clear();spotifyPendingUris_.clear();
    spotifyPendingPosition_=shuffle && playlist->tracks>1?int(QRandomGenerator::global()->bounded(playlist->tracks)):0;
    spotifyPendingShuffle_=shuffle?1:0;
    spotifyPendingTitle_=playlist->name;
    loading_=true;status_=QObject::tr("Finding a Spotify device...");
    spotifyDevicesRequest_=spotify_.devices();
}

void Shell::spotifyPlayOn(const QString& deviceId,const QString& deviceName) {
    if(spotifyPendingContext_.isEmpty() && spotifyPendingUris_.isEmpty())return;
    spotifyCommandNote_=spotifyPendingTitle_;
    spotifyCommandDetail_=QObject::tr("Playing on %1").arg(deviceName);
    qInfo().noquote()<<"spotify: play"<<spotifyPendingTitle_<<"on"<<deviceName
        <<(spotifyPendingContext_.isEmpty()?QStringLiteral("(%1 track queue)").arg(spotifyPendingUris_.size()):QStringLiteral("(playlist context)"));
    spotifyCommandRequest_=spotify_.play(deviceId,spotifyPendingContext_,spotifyPendingOffset_,spotifyPendingUris_,spotifyPendingPosition_);
    spotifyAfterPlayShuffle_=spotifyPendingShuffle_;spotifyPlayDevice_=deviceId;
    spotifyPendingContext_.clear();spotifyPendingOffset_.clear();spotifyPendingUris_.clear();
    spotifyPendingPosition_=-1;spotifyPendingShuffle_=-1;
    // The device page, when one was shown, has done its job.
    if(!pages_.isEmpty() && pages_.last().spotify==QLatin1String("devices"))pages_.removeLast();
    emit changed();
}

void Shell::probeSpotifyThisPc() {
    if(!spotify_.signedIn() || spotifyDeviceProbe_ || diagnostics::safeMode())return;
    spotifyDeviceProbe_=spotify_.devices();
}

void Shell::activateSpotifyThisPc() {
    if(spotifyThisPcState_==1 && !spotifyThisPcId_.isEmpty()) {
        // Ready: move what is playing to this PC.
        spotifyCommandRequest_=spotify_.transfer(spotifyThisPcId_);
        spotifyCommandNote_=QStringLiteral("Spotify");spotifyCommandDetail_=QObject::tr("Playing on this PC");
        qInfo().noquote()<<"spotify: transfer playback to this PC";
        QTimer::singleShot(1500,this,[this]{if(spotify_.signedIn())spotify_.nowPlaying();});
        return;
    }
    if(!spotifyDesktopRunning()) {
        // Start the desktop app minimised so it joins the account as a Connect speaker, then look again.
        const QString exe=spotifyDesktopExe();
        const bool started=exe.isEmpty()?QDesktopServices::openUrl(QUrl(QStringLiteral("spotify:")))
                                        :QProcess::startDetached(exe,{QStringLiteral("--minimized")});
        qInfo().noquote()<<"spotify: start the desktop app"<<(exe.isEmpty()?QStringLiteral("(spotify: URI)"):exe)<<"started="<<started;
        if(!started) {
            showMessage(QObject::tr("Spotify"),QObject::tr("The Spotify app could not be started on this PC. Install it from spotify.com."),MessageKind::Page);
            emit changed();return;
        }
        notify(QObject::tr("Spotify"),QObject::tr("Starting Spotify on this PC..."));
        for(int ms:{6000,15000})QTimer::singleShot(ms,this,[this]{probeSpotifyThisPc();});
        return;
    }
    showMessage(QObject::tr("This PC"),QObject::tr("Spotify is running on this PC but your account does not list it as a device. "
        "Make sure the Spotify app here is signed in to the same account as this page and your phone; it can take a minute "
        "to appear after it starts."),MessageKind::Page);
    probeSpotifyThisPc();
    emit changed();
}

bool Shell::activateSpotify(const Entry& entry) {
    switch(entry.action) {
    case Action::SpotifyApp:openSpotify();return true;
    case Action::SpotifySignIn:
        if(kioskMode()) {
            // The sign-in is a web page in a browser; with only a pad there is nobody to answer it (same rule as Discord).
            showMessage(QObject::tr("Spotify"),
                QObject::tr("Signing in to Spotify opens a web browser and needs a keyboard and mouse once.\n\nUse Power > Exit to Desktop, sign in from the XMB desktop window, then return to kiosk mode."),
                MessageKind::Page);
            emit changed();
            return true;
        }
        notify(QObject::tr("Spotify"),QObject::tr("Finish signing in in the browser."));
        spotify_.signIn();
        return true;
    case Action::SpotifySignOut:
        showConfirm(QObject::tr("Do you want to sign out of Spotify on this PC?"),QString(),[this]{
            spotify_.signOut();spotifyPlaylists_.clear();spotifyNowPlaying_={};
            qInfo().noquote()<<"spotify: signed out; the remembered sign-in was removed";
            notify(assets_.text("system_plugin","msg_signed_out",QObject::tr("Signed out.")),QStringLiteral("Spotify"));
            emit changed();
        });
        return true;
    case Action::SpotifyNowPlaying:spotify_.nowPlaying();return true;
    case Action::SpotifyLiked:openSpotifyList(QStringLiteral("liked"),{},entry.title,{});return true;
    case Action::SpotifyPlaylist:openSpotifyList(QStringLiteral("playlist"),entry.value,entry.title,entry.setting);return true;
    case Action::SpotifyTrack:startSpotifyPlay(entry);return true;
    case Action::SpotifyDevice:
        if(entry.value==QLatin1String("this-pc")){activateSpotifyThisPc();return true;}
        spotifyPlayOn(entry.value,entry.title);return true;
    default:return false;
    }
}

void Shell::spotifyCommand(OptionCommand command) {
    QString note;
    switch(command) {
    case OptionCommand::SpotifyPause:spotifyCommandRequest_=spotify_.pause({});note=QObject::tr("Paused");break;
    case OptionCommand::SpotifyResume:spotifyCommandRequest_=spotify_.play({},{},{},{});note=QObject::tr("Resumed");break;
    case OptionCommand::SpotifyNext:spotifyCommandRequest_=spotify_.next({});note=QObject::tr("Next track");break;
    case OptionCommand::SpotifyPrevious:spotifyCommandRequest_=spotify_.previous({});note=QObject::tr("Previous track");break;
    default:return;
    }
    spotifyCommandNote_=QStringLiteral("Spotify");spotifyCommandDetail_=note;
}

}

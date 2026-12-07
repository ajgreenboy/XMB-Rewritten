#pragma once
#include <QObject>
#include "async_identity.h"
#include "preferences.h"
#include "overscan.h"
#include "media_library.h"
#include "playback_queue.h"
#include "interaction_audio.h"
#include "notification_toast.h"
#include "profiles.h"
#include "playlists.h"
#include "spotify_client.h"
#include "dlna_client.h"
#include "steam_activity.h"
#include "steam_achievement_fetch.h"
#include "trophy_data.h"
#include <QSet>
#include <QTimer>
#include "tailscale_client.h"
#include "wol_client.h"
#include "homeassistant_client.h"
#include "file_ops.h"
#include "weather_client.h"
#include "phone_remote.h"
#include "self_check.h"
#include "discord_client.h"
#include "content_registry.h"
#include "jellyfin_client.h"
#include "jellyfin_stream.h"
#include "jellyfin_player.h"
#include "video_panel.h"
#include "jellyfin_setup.h"
#include "steam_owned.h"
#include "steam_accounts.h"
#include "steam_switch.h"
#include "steam_refresh.h"
#include "steam_collections.h"
#include "controller_mode.h"
#include "steam_account_state.h"
#include "steam_store.h"
#include "steam_downloads.h"
#include "steam_title_state.h"
#include "steam_health.h"
#include "steam_library.h"
#include "steam_quit.h"
#include "steam_hidden.h"
#include "steam_stall.h"
#include "steam_stall_win.h"
#include "launch_plan.h"
#include "subtitles.h"
#include "release_source.h"
#include "hydra_library.h"
#include "rawg_client.h"
#include "p3t.h"
#include <QTimer>
#include <QElapsedTimer>
#include <QDateTime>
#include <QVector>
#include <QThreadPool>
#include <QImage>
#include <functional>
#include <memory>
#include <QPointer>
#include <QProcess>
class QMediaPlayer;
class QWidget;
class QAudioOutput;
class QVideoSink;

namespace xmb {
class LaunchCover;   // launch_cover.h
class MusicTap;
class Assets;
class SteamArtwork;
struct ReleaseGameQueue;
struct SteamCmdUi;   // steamcmd_shell.cpp
struct SeerrUi;
class RawgArtwork;
class ImportedArt;
enum class Action { Unavailable, SettingsPage, SettingChoices, SetSetting, EditName, CreateUser, SelectUser, Wallpaper, Theme, Information, Library, ChooseLibrary, File, Folder, Launch, LaunchSteam, InstallSteam, SteamFolder, SteamStoreBrowse, SteamStoreSection, LaunchApp, OpenUrl, RefreshContent, RefreshFriends, ImportApps, ArtworkSettings, JellyfinApp, JellyfinFolder, JellyfinPlay, JellyfinMore, JellyfinSignOut, SteamDownloads,
    // A free-text search of the signed-in server's own library: the row asks the view for the XMB
    // keyboard (through requestJellyfinFieldEdit with the field key "search") and pushes a result
    // page whose rows carry the same Play/Resume semantics as a folder.
    JellyfinSearch,
    // The in-XMB Jellyfin sign-in page (audit/JELLYFIN-NATIVE.md, "Sign-in inside the XMB"). A field row opens
    // the on-screen keyboard for that field (Entry::value names it: server, username, password), Submit sends
    // the request and Cancel leaves the page and aborts anything in flight. They are ordinary rows on an
    // ordinary page, so the pad reaches them through the same horizontal/vertical/activate/back path as
    // every other row and no modal dialog can turn pollController off.
    // JellyfinSignInRemember is the explicit "stay signed in" opt-in: Cross toggles it, and only an
    // accepted sign-in with it on writes the DPAPI-protected session record.
    JellyfinSignInField, JellyfinSignInSubmit, JellyfinSignInCancel, JellyfinSignInRemember,
    // Setting Jellyfin up from inside the XMB (audit/JELLYFIN-SETUP.md). JellyfinSetup is the TV/Video Services
    // row shown while no Jellyfin server is registered; it opens the setup page, whose rows are the address field
    // (the XMB keyboard), Check Server, Add/Save, Look for Servers and one row per server the network answered.
    JellyfinSetup, JellyfinSetupField, JellyfinSetupCheck, JellyfinSetupSave, JellyfinSetupFind, JellyfinSetupPick,
    // Settings > System Settings > Restore Default Settings: a real, confirm-gated action that puts every
    // preference this build owns back to its default for the active profile. It is app state only - no host
    // setting, library path or profile is touched - and the confirmation box names exactly what is reset.
    ResetPreferences,
    // Users > Steam Account (FIDELITY-BEHAVIOUR U4): the two-step account-switch surface the data layer
    // (steam_accounts.h) has carried with no UI. SteamAccounts opens the page, SteamAccountSwitch is one
    // account's row and runs the existing handoff plan for it. There is no console analogue: the 4.93 XMB
    // binds a PSN account, and no local frame shows a console account-switch page, so the surface is this
    // app's ordinary page of rows (see openSteamAccounts()).
    SteamAccounts, SteamAccountSwitch,
    // SteamCMD (steamcmd_shell.cpp, audit/STEAMCMD.md): every row of the SteamCMD pages and of its jobs in Download
    // Management. Entry::value is "command|argument"; the shell decides what it means for the page it is on.
    SteamCmd,
    // One group folder of a page the item menu's Group Content rebuilt (an "A".."Z"/"#" letter row). Its
    // value is the group's key; activating it pushes that key's rows. It exists only inside a grouped page.
    GroupFolder,
    // Users > Turn Off System (category_user.xml's first query, #seg_poweroff, class xmlpoweroff): opens the same
    // "Turn Off the System?" confirmation the PS menu reaches, so the shutdown path stays one implementation.
    TurnOffSystem,
    // Host power rows after Turn Off System (system_power.h; not firmware rows): Restart and Sleep, each confirmed.
    RestartSystem, SleepSystem,
    // Desktop Mode rows (INFERRED: the firmware has no such rows; audit/DESKTOP-MODE.md). Switch hides the XMB and keeps the
    // process alive; Exit quits with code 0 so the kiosk watchdog stops.
    SwitchToDesktop, ExitToDesktop,
    // Music/Photo > Playlists (category_music.xml / category_photo.xml #seg_playlist_mgmt, playlist_plugin):
    // the folder itself, its Create New Playlist row, and one stored playlist (value = its id).
    PlaylistFolder, CreatePlaylist, Playlist,
    // Music > Spotify (spotify_shell.cpp, audit/SPOTIFY.md): the column row, sign-in/out, Now Playing, Liked Songs,
    // one playlist (value = id, setting = its URI), one track (value = URI) and one Connect device (value = id).
    SpotifyApp, SpotifySignIn, SpotifySignOut, SpotifyNowPlaying, SpotifyLiked, SpotifyPlaylist, SpotifyTrack, SpotifyDevice,
    // Music > Jellyfin Music (jellyfin_music_shell.cpp, audit/JELLYFIN-MUSIC.md): the column row (value = the registered app's id)
    // and one list or item of the music pages (value = its id, setting = its kind: artists, albums, playlists, songs, recent,
    // random, search, lib, artist, album, playlist; option = the music library it is scoped to).
    JellyfinMusicApp, JellyfinMusicNode,
    // Search for Media Servers (dlna_shell.cpp, audit/DLNA.md): the scan row, one found server (value = its index),
    // one server folder (value = object id), and one server photo (value = its URL). Audio and video items are
    // ordinary File rows whose value is the server's http URL.
    DlnaScan, DlnaServer, DlnaFolder, DlnaPhoto,
    // Network > Tailscale (tailscale_shell.cpp, audit/TAILSCALE.md): the column row, On/Off (value "up"/"down"),
    // the exit-node page, one exit-node choice (value = its IP, empty for none), one tailnet device (value = its IP).
    TailscaleApp, TailscaleToggle, TailscaleExitNodes, TailscaleExitNode, TailscalePeer,
    // Network > Wake on LAN and Home Assistant (home_shell.cpp, audit/HOME-SERVICES.md): the column rows, one machine
    // (value = its id), the add page, one neighbour to add (value = its MAC), one HA group (value = its index) and one
    // HA entity (value = its entity id).
    WolApp, WolWake, WolAddPage, WolAdd, HaApp, HaGroup, HaEntity,
    // Network > Weather (weather_shell.cpp): the column row and the Units toggle.
    WeatherApp, WeatherUnits,
    // PlayStation Network column (psn_shell.cpp, psn_pages.h): the Sign In page, the Account Management page push (value
    // "root" or "info") and a leaf row that explains the connection it would need (value = its title). No PSN connection exists.
    PsnSignIn, PsnPage, PsnLeaf,
    // The in-XMB folder browser (folder_browse_shell.cpp): one folder or drive row (value = its path) and the
    // "Use This Folder" row (value = the folder being shown).
    BrowseOpen, BrowseUse, BrowseFile,
    // Settings > System Settings > System Check (system_check_shell.cpp).
    SystemCheck,
    // A user's Information page (P4): its Icon row (opens the icon page) and User Name row (the name page); one
    // icon choice (value = Profile::icon key), the "From a File" row, and one picture in the Pictures folder
    // (value = its path). The page's user id is Page::userInfo.
    UserInfoIcon, UserInfoName, UserIconChoice, UserIconFromFile, UserIconFile,
    // F5 in-game XMB (audit/INGAME-XMB-DESIGN.md): the firmware's seg_gameexit row (class xmlgameexit, key gameexit) and the
    // Game column's seg_manual row. Both exist only while a title runs and the XMB was raised over it (inGame()).
    QuitGame, GameManual,
    // ZF2 (audit/ZF-TEXT-ENTRY.md, INFERRED: the firmware has no such row): type into the running title through the XMB's own keyboard.
    EnterText,
    // Photo > Photo Gallery (category_photo.xml #seg_hakoniwa): the recreated hakoniwa library area (gallery_*.cpp, audit/PHOTO-GALLERY.md).
    PhotoGallery,
    // Network > Phone Remote (phone_remote_shell.cpp, audit/HANDOFF-2026-11-09 D11): a LAN web page that drives the
    // XMB from a phone. The column row toggles it on and shows the pairing code and URL. Native-only, off by default.
    PhoneRemote,
    // Settings > System Settings > System Update (updater_shell.cpp, D7): checks GitHub releases for a newer version
    // and reports. Native-only; the firmware's System Update wizard is a 29-page PSN channel this build does not have.
    SystemUpdate,
    // Network > Wi-Fi Networks (wifi_shell.cpp, D10): lists the host's wireless networks. Native-only; connecting
    // (with a passphrase prompt) is the next step.
    WifiApp,
    // A WPA2-PSK network row on the Wi-Fi page: Cross asks for the passphrase on the XMB keyboard and joins it.
    WifiConnect,
    // Accessory Settings > Bluetooth Devices (bluetooth_shell.cpp, D10): lists and pairs Bluetooth controllers and
    // headsets. Native-only.
    BluetoothApp, BluetoothPair,
    // Game Settings > Install controller driver (controller_mode.h): runs the bundled, re-verified ViGEmBus installer after a confirmation.
    ControllerDriver,
    // Game Settings > Force VSync (NVIDIA) (gpu_vsync_shell.cpp): asks, then runs xmb-gpu-profile elevated to force VSync on in the driver's global profile or to put the previous value back.
    GpuVsync,
    // First-run setup (setup_shell.cpp, D8, audit/FIRST-RUN.md): every row of the setup pages and Settings > System Settings > Run Setup Again.
    // Entry::value is the command ("next", "fw:use|<path>", ...); the page it sits on is told apart by its first row id "setup:<step>...".
    Setup,
    // Game > Saved Data / Memory Card Utility: presentation only, no console save-data backend.
    SaveData, ImportSource, ReleaseFolder, ReleaseDownload, DownloadManager, DebridToken, FlareSolverrUrl, ApiKeyPage, ApiKeyEnter, ApiKeyClear,
    BrowseGames, BrowseGenres, SearchGames, GameSearchResult, GameGenrePick, GameDetailsDownload, GameSourcePick, GameRetry, GameDownloadDrive, GameDownloadConfirm,
    // Game > Steam: the folded hub that lists Steam Store and All Games behind one column folder.
    SteamHub,
    // Game > Download Games: the folded hub that lists Browse, Import Source and the imported source folders.
    DownloadHub,
    // Game > Manage: the folded hub that lists Refresh Game Library and Import Games and Apps.
    ManageHub, PendingInstallers, PendingInstaller, InstallPendingInstaller, VerifyPendingInstaller, InstallPendingInstallerVisible, InstallerClose, Seerr, ReleaseGameJob,
    // Game > Manage > Add a Game (add_game_shell.cpp, audit/LOCAL-GAME-ADD.md): the controller-driven local-game
    // add flow. AddGame opens the page; AddGameChooseExe / AddGameChooseArtwork open the in-XMB file browser in
    // .exe / image mode; AddGameField is a field row (Entry::value names it: "title", "artwork"); AddGameSave
    // writes the registration into apps.json and AddGameCancel (and Circle) leave without saving anything.
    AddGame, AddGameChooseExe, AddGameField, AddGameChooseArtwork, AddGameSave, AddGameCancel,
    SteamStoreSearch,
    TrophySet };
struct Entry {
    QString id,title,detail,container,texture;
    Action action=Action::Unavailable;
    QString value;
    QString setting;
    QVariant option;
    QString themeIcon; // the PS3 theme (.p3t icontable) id that replaces this icon, e.g. "icon_game_setting"
    QImage artwork; // provider images decoded off the render thread
    QString artworkUrl; // a remote picture still to fetch for `artwork` (Spotify covers); empty elsewhere
    QString backgroundPath; // local PIC1.PNG or another full-screen item background
    QString previewAudioPath; // local SND0.WAV/.OGG/.MP3/.AT3 hover preview audio next to a title or save
    QString localPath;        // the folder a dev_hdd0 row stands for (a PS3 save), for Copy/Delete; empty elsewhere
    // Where a generated row's title and icon came from: "xmbml" (the view's title_rsc/icon_rsc), "rco"
    // (a label the firmware builds in a plugin, resolved through its own RCO strings), "builtin" (the
    // last-resort literal this build shipped) or "fallback" (the whole column kept its built-in rows).
    // Empty on hand-written rows, so the entry dump stays quiet about the rest of the XMB.
    QString source;
    bool gameTile=false,friendRow=false;
    // Unix seconds Steam recorded for this title's last session; 0 when never recorded. Only a real date is ever set.
    qint64 lastPlayed=0;
    // The artwork is a title's transparent logo (logo_tiles.h): drawn unframed and letterboxed, never boxed or cropped.
    bool logoArt=false;
    bool rawgArtworkVisible=false; // this row displays RAWG artwork and needs provider credit
    int presenceState=0;              // meaningful only when presenceKnown (persona state 0 offline, else online)
    bool presenceKnown=false;         // a real source gave this person a presence value; false draws no status dot
    QString statusText;               // the friend's own real status line, shown in the speech bubble; empty draws none
    QString profileUrl;               // the friend's real profile page, for the Triangle menu's Profile row
    // A row this build cannot act on but still lists, so the reason stays reachable and the state stays
    // visible: drawn dimmed, and only the Continue Watching page sets it today (a remembered title whose
    // file is gone). Everything else leaves it false, so no other row renders differently.
    bool disabled=false;
    // This row's artwork is an icon-sized picture even though it is loaded from a file (container "file"):
    // the Photo column's `Photo Gallery` row draws the firmware's own hakoniwa.png, which is 180x180, where an
    // installed title's ICON0.PNG is a wide card. The view's wide-tile rule reads this so the gallery keeps the
    // icon box the console gives it (the one-line view hunk in audit/FIDELITY-SURFACES.md's appended section).
    bool iconSized=false;
    // The value drawn on the right of a focused row, above every other source the view consults. The sign-in
    // page's three fields use it (server URL, user name, and the password as dots); every other row leaves it
    // empty, so the view falls through to Shell::valueText() exactly as before and no existing frame changes.
    QString fieldValue;
    // True on a non-selectable section label row in a column (the Game column's "Download Games" /
    // "Manage" headings). The view draws it as a dim caption and navigation skips over it.
    bool sectionHeader=false;
    // The Settings page a row belongs to ("system", "network", "device", ...), empty on every other row. It is
    // what lets the shell resolve a row's live value and its information page through host::rowValue /
    // host::rowDetail - the machine half of the settings source layer - without every call site naming the
    // page again. Set by the Settings page builders in settings_menu.cpp only.
    QString settingsPage;
    // Remote media progress supplied by the authenticated provider, never a local file resume key.
    QString mediaKind;
    qint64 resumeMs=0,durationMs=0;
    bool played=false,favorite=false;   // the server's UserData flags (Jellyfin rows)
    QString seriesId;                   // a Jellyfin episode's series, for Play Next Episode
    // A Jellyfin music row: the line "artist - album" its detail starts with, and what the player's Now Playing page
    // shows for the track (a server stream carries no usable tags), with the album whose cover it wears.
    struct MusicMeta { QString info, artist, album, albumId, albumTag; };
    std::shared_ptr<const MusicMeta> music;   // one pointer, not five strings: Entry is copied by the thousand (Steam rows)
};
struct Category { QString id,title,container,texture; QVector<Entry> entries; QString themeIcon; };
// Item-level Triangle options menu: the firmware builds it per item from explore_plugin_full's English text
// table, with Information always the last row and the other rows appearing only under their own conditions
// (audit/ITEM-MENU-INFO-FIRMWARE.md A3-A4). There is no Close row: Circle/Escape close the list.
// The same panel carries the in-player rows (subtitles, audio tracks, repeat, shuffle), which is where the
// firmware's video control panel keeps its subtitle and audio-change buttons.
enum class OptionCommand { Activate, Information,
    // The firmware's date-pair sort rows (msg_*_date_f/_r); the sort itself is this build's, over the
    // timestamps the listed files and folders actually carry.
    SortCreatedAscending, SortCreatedDescending, SortUpdatedAscending, SortUpdatedDescending, SortMenu,
    // The firmware's per-item file commands. Listed (not selectable) only for local content, because this
    // build has no copy or delete backend yet; the row's note says so.
    Copy, Delete,
    SubtitlesOff, SubtitleTrack, AudioTrack, RepeatMode, ToggleShuffle,
    // The Continue Watching page's own command: forget the remembered position for this row. Only the
    // page that lists resume points offers it (buildOptions gates on the row id). This command has no
    // firmware row, so its label is the one native wording the item menu keeps.
    RemoveResume,
    // msg_play_begin: restart from the top when a resume record exists (a Jellyfin item or a local file).
    PlayFromBeginning,
    // Group Content's level and its two answers (msg_folder_class, msg_title_folder "By Title", msg_all "All"),
    // offered only where optionGroupable() holds. They rebuild the open page's row vector; the page keeps the
    // ungrouped rows so All is reversible and no rescan is needed.
    GroupMenu, GroupByTitle, GroupAll,
    // Playlists: "Add to Playlist" (msg_add_to_playlist) on a local music/photo row opens a level of the
    // user's playlists of that kind (msg_select_playlist); a playlist row offers Delete; a row inside a
    // playlist offers Delete, which takes it out of the playlist and leaves the file alone.
    AddToPlaylist, AddToPlaylistTarget, PlaylistDelete, PlaylistRemoveItem,
    // Spotify's Now Playing row: playback commands sent to the active Connect device.
    SpotifyPause, SpotifyResume, SpotifyNext, SpotifyPrevious,
    // A Spotify playlist row: play the whole playlist from its start, or shuffled from a random track.
    SpotifyPlayAll, SpotifyShuffleAll,
    // Jellyfin's streaming ceiling: the list (from an item row or the player panel) and one choice in it.
    JellyfinQuality, JellyfinQualityTarget,
    // The player panel (audit/JELLYFIN-PLAYER.md): a server audio stream to re-open the title with, the chapter list and
    // one chapter in it.
    JellyfinAudioStream, PlayerChapters, PlayerChapterTarget,
    // Phase 2 (audit/JELLYFIN-PLAYER.md): the item menu's watched and favourite toggles, and the player panel's speed list.
    JellyfinTogglePlayed, JellyfinToggleFavorite, PlayerSpeed, PlayerSpeedTarget, ToggleAutoplayNext,
    // Music (audit/MUSIC-PLAN-2026-11-16.md): play an album, an artist's songs or a playlist from its row, in order or shuffled.
    JellyfinPlayAll, JellyfinShuffleAll,
    // A registered Jellyfin app's own row: reopen the setup page on its address (Change Server Address).
    JellyfinChangeAddress,
    // Edit (explore_plugin msg_edit) on a playlist row or an item inside one opens the two-pane editor
    // (View's playlist editor; audit/PLAYLIST-EDITOR.md), where Move lives. Add All (msg_add_all_playlist, a
    // string explore_plugin carries too): every local file of the column's kind on the page into one chosen
    // playlist.
    PlaylistEdit, AddAllToPlaylist, AddAllToPlaylistTarget,
    // Copy's destination level (file_ops.h): one library folder (MenuOption::index into copyTargets_).
    CopyTarget,
    // Multi-select copy/delete (BEHAVIOUR-GAPS 5, DIALOGS-FIRMWARE D6/D7): Copy Multiple / Delete Multiple
    // open a marking mode on the page; Cross toggles a row, Triangle opens the decide menu (Select All /
    // Clear All / OK / Cancel), and OK fans the marked set into fileOps_.copy()/deleteToRecycleBin().
    CopyPlural, DeletePlural, SelectAll, DeselectAll, MultiSelectDecide, MultiSelectCancel,
    // A Steam game row's hand-offs to the Steam client (steam:// links); MenuOption::index picks which.
    SteamLink,
    // SteamCMD: index 0 install, 1 update, 2 validate (the title's Steam app id is the row's value); SteamCmdSetup opens its page.
    SteamCmdJob, SteamCmdSetup,
    // A user row's menu (explore_plugin table 0x27dc40, FUN_0008cdf4): Log Out, Automatic Login, Delete and
    // Information with two or more users, Information alone with one. Delete runs the traced two-step ask.
    UserLogOut, UserAutoLogin, UserDelete,
    // Automatic Login's On/Off level (table 0x27dc50): MenuOption::index 1 = On, 0 = Off.
    UserAutoLoginTarget,
    // A Jellyfin image subtitle the client cannot draw: re-open the title with that stream burned into a
    // server transcode (MenuOption::index is the server's stream index).
    SubtitleBurnIn, ReleaseDownloadCancel, ReleaseDownloadRetry, ReleaseDownloadPause, ReleaseDownloadResume, ReleaseDownloadPauseAll, ReleaseDownloadResumeAll, SeerrDownloadPause, SeerrDownloadResume, SeerrDownloadCancel, SeerrDownloadWatch, SteamDownloadStart, SteamDownloadResume,
    // A friend row's Triangle menu (friends_ui.h): Profile opens the friend's real profile page; Status and Comment are listed with the reason they cannot act.
    FriendProfile, FriendStatus, FriendComment,
    SortPlaytimeDescending, SortSizeDescending, SortTitleAscending,
    GroupByCollection, GroupByStatus,
    SteamToggleFavorite, SteamCollectionMenu, SteamCollectionToggle, SteamCollectionCreate,
    SteamLaunchOptions, SteamControllerMode, SteamStoreSearch, SteamCmdChooseLibrary, SteamCmdChooseLibraryTarget,
    InGameScreenshot,
    // A PS3 saved-data row (save_data.cpp): Copy backs the save folder up into <data>/savedata-backup, Delete moves it
    // to the Recycle Bin after the firmware's own ask. Both go through FileOperations (file_ops.h) and its refusals.
    SaveDataCopy, SaveDataDelete };
// A label read from the RCO text table: the key plus the English string it should resolve to. The fallback
// is used only when the local flash image has no table; whenever the RCO is present, its value is the label.
struct OptionLabel { const char* key=nullptr; QString fallback; };
struct MenuOption {
    QString title;
    OptionCommand command=OptionCommand::Activate;
    int index=-1;          // the row's payload: a subtitle track index or an audio track index
    bool enabled=true;     // false: listed but not selectable, and `note` says why (no pretending)
    bool active=false;     // the current choice, marked in the player panel
    QString note;          // one line under the list while this row has focus (a reason, a file name)
    QString labelKey;      // the explore_plugin_full key the title was read from; empty when none exists
    QString condition;     // why the row is in this particular list (the panel log and the options dump)
    // True on the first row of a visual group that starts below the firmware's gap. The builder sets it on
    // the first item action when the list-level/utility rows above it exist; it is the only group data the
    // view gets, so the view owns the measured y anchors and no per-context offset lives in the shell
    // (audit/ITEM-MENU-INFO-FIRMWARE.md G2: Sort By/Group Content ink 301-362, Start/Delete/Information
    // 539-638, with the gap between).
    bool dividerBefore=false;
    // The two flags the firmware's item menu draws and this build's shell did not carry
    // (FIDELITY-SURFACES 6.3/6.5/6.6, re-measured on frames/menu-options-open.png this pass):
    //   submenu    the row opens a second level, so the view draws the right-pointing chevron at x 1573..1583
    //              on this row's centre line. True on Sort By and Group Content.
    //   gateBadge  the row carries the small purple square the frame shows after its label (13x14 px at
    //              x 1517..1529, y 345..358, fill #BF4EA6 with a dark inner rect). True on Group Content only.
    // Neither is a capability claim: both are what the settled 4.93 frame draws on these two rows.
    bool submenu=false;
    bool gateBadge=false;
};
// One audio track QMediaPlayer reports for the loaded media. `switchable` turns false the moment this
// build asked for it and the player's own activeAudioTrack() did not follow, and then `reason` says so.
struct AudioTrackInfo { QString label; bool switchable=true; QString reason; };
// The console's notification pop-up. The firmware builds it from system_plugin's page_notification page:
// a Plane carrying tex_notification (the 64x64 plaque), a notification_icon_a/b Plane carrying a
// tex_notification_* 100x100 glyph, and Text objects to the right of the icon (notification_message_a in
// the one-line variant, notification_label0_b/1_b/2_b in the three-line one). The page is composed by
// basic_plugins.prx FUN_0000773c, which grows the plate by 1 unit per text row past three. This shell keeps
// the queue and the lifetime; View draws the composite (audit/NOTIFICATIONS.md).
struct Notification {
    QString title;   // notification_message_a / notification_label0_b
    QString detail;  // notification_label1_b; empty for the one-line variant
    QString icon;    // a system_plugin texture name: tex_notification, tex_notification_<kind>
    qint64 expiresAt=0; // Shell's notification clock, milliseconds
    qint64 decideAt=0;  // the end of the show phase, where the hold-or-hide decision is made
    bool decided=false;
};
// The surface a message is drawn on. The firmware assembles each of the five from a different set of
// pieces (audit/DIALOGS-FIRMWARE.md section 2), so the kind is a decision the shell makes where it sets
// the message, not something the view infers from the string:
//   Inline     D3 - one line in the list's own label column. No plate, rules, hint or frame treatment
//                   (measured, frame 14.4 s: "There are no content items." at x 630, centre y 504).
//   Page       D4 - icon + left title above a flat rule at y 197, centred body at y 509, flat rule at
//                   y 877, one Back hint at x 1155 (measured, frame 20.6 s). No dim.
//   Box        D1 - the run-time message box: the RCO plate (tex_msgdialog_bg over tex_msgdialog_bg2),
//                   exactly two tex_msgdialog_bar bars at the box's own width, and a two-button hint row
//                   (Cross msg_ok / Circle msg_cancel). Spec-only: no local frame shows a modal.
//   ErrorCode  D2 - the D4 frame around a scrollable Suggested Actions body with Enter/Back hints.
//                   Spec-only: no local frame shows an error-code page.
//   Info       D5 - the D4 frame with Key: value rows built from firmware strings.
enum class MessageKind { None, Inline, Page, Box, ErrorCode, Info };
// The Box's answers, in the shell's own model order: No is 0 because it is the answer the captured frame
// focuses - the console's default and the non-destructive one - and Yes is 1. The box DRAWS them the other
// way round: Yes is the left label and No the right (audit/DIALOGS-FIRMWARE.md 10.2 / section 11), so this
// index never encodes screen space. The one place the two orders meet is Shell::boxChoiceSlot().
enum class BoxChoice { No = 0, Yes = 1 };
class Shell final:public QObject {
    Q_OBJECT
public:
    Shell(QString dataDirectory,Assets& assets,QObject* parent=nullptr);
    ~Shell() override;
    QString artworkStatus() const { return artworkStatus_; }
    void retryArtwork();
    // Logged out (P3), the XMB is the console's category_user_login.xml: the Users column alone. The view reads
    // the bar through this accessor, so the other columns are absent there while category_ stays 0 (Users).
    const QVector<Category>& categories() const { return loggedOut_?loginCategories_:categories_; }
    bool loggedOut() const { return loggedOut_; }
    const QVector<Entry>& entries() const;
    int category() const { return category_; }
    int selection() const { return pages_.isEmpty()?selections_[category_]:pages_.last().selection; }
    int depth() const { return int(pages_.size()); }
    quint64 pageIdentity() const { return pages_.isEmpty()?0:pages_.last().identity; }
    // True when the open top page is one the console's sysconf_plugin draws (the Settings rows' pages).
    bool topPageLoadsPlugin() const { return !pages_.isEmpty() && pages_.back().sysconfPlugin; }
    const QVector<Entry>& entriesAt(int depth) const;
    int selectionAt(int depth) const;
    // Retained for the renderer's historical capture diagnostic. Normal list
    // navigation clamps at its bounds and never accumulates a column offset.
    int columnSink() const { return columnSink_; }
    QString pageTitle() const { return pages_.isEmpty()?QString{}:pages_.last().title; }
    QString message() const { return message_; }
    // Which surface the message is drawn on (see MessageKind). message() carries the text: for Inline the
    // line itself, for the other kinds "Title\n\nbody" where a single first line is the header.
    MessageKind messageKind() const { return messageKind_; }
    // The Suggested Actions bullets of an ErrorCode page (the firmware's msg_errorcode_solution_* family;
    // this build's actions are its own because no local firmware code produces a PS3 error code here).
    const QStringList& messageActions() const { return messageActions_; }
    // The Box's answer row. 0 = No (the default showConfirm starts on), 1 = Yes, and -1 when the message is not
    // a Box with answers: an information-only Box raised with showMessage keeps the single-action behaviour it
    // has always had, so no call site suddenly needs a choice. Left/Right move the pair (the same keys and pad
    // bits that already reach Shell::horizontal), Cross confirms the focused answer, Circle cancels.
    int boxChoice() const;
    // The same focus in the order the box draws it: 0 = Yes (the left answer), 1 = No (the right one), -1 = no
    // answer row. dialogs.cpp compares its {Yes, No} pair against this, so the halo marks the live selection
    // instead of the console's default. The frame puts Yes at x 1183 and No at x 1341 (audit 10.2).
    int boxChoiceSlot() const;
    void setRenderer(const QString& renderer) { renderer_=renderer; }
    int dateFormat() const { return preferences_.value("clock/dateFormat").toInt(); }
    int theme() const { return preferences_.value("appearance/colour").toInt(); }
    QString fontFamily() const;
    QString valueText(const Entry& entry) const;
    // Small line under a row (reference: the signed-in user's name under user-scoped items like Trophy Collection).
    QString subtitleText(const Entry& entry) const;
    QString clockText() const;
    QDateTime clockDateTime() const;
    // Local capture override only; never changes or persists the host clock.
    void setClockOverride(const QDateTime& when) { clockOverride_=when;emit changed(); }
    int backgroundMode() const { return preferences_.value("appearance/background").toInt(); }
    // The Theme list's current value: the stored theme file, or the Classic sentinel (kClassicThemeValue) for the
    // system theme on the classic background (no theme file, appearance/background 1).
    QVariant themeSettingValue() const {
        const QString file=preferences_.value("appearance/theme").toString();
        return file.isEmpty() && backgroundMode()==1?QVariant(QStringLiteral("classic-theme")):QVariant(file);
    }
    // Backdrop Dimming level (backdrop_legibility.h): 0 Off, 1 Low, 2 Medium. Stored values are validated 0..2 (preferences.cpp); the view clamps again.
    int backdropDimming() const { return preferences_.value("appearance/backdropDimming").toInt(); }
    // TV overscan, whole percent 0..10 (overscan.h, audit/OVERSCAN.md): how far the whole XMB shrinks toward the centre. 0 draws as before.
    int overscanPercent() const { return xmb::overscan::clampPercent(preferences_.value("display/overscan").toInt()); }
    QString wallpaper() const { return preferences_.value("appearance/wallpaper").toString(); }
    // The tenth column (FIDELITY-ROOT-BAR C1/#5). The 4.93 console draws NINE categories and no TV / Video
    // Services column: category_tv.xml's root view lists only content providers (the welcome store query, the
    // in-game exit and the tv content list), so with nothing registered the column has no rows and the bar
    // never shows it. This build's TV column is where imported channel apps (and the Jellyfin surface) live,
    // so it stays on by default; `appearance/tvColumn` = false drops the category and the bar reflows to the
    // console's nine. That is the console-parity setting, and the only one that changes the category count.
    // An unset or unreadable value means ON, so a data directory that never wrote the key keeps today's XMB.
    bool tvColumnVisible() const;
    // The PS3 theme in use (Theme Settings > Theme), decoded in memory from its .p3t: empty path = the system's own.
    QString themePath() const { return theme_.path; }
    // A theme with several pictures shows its last one. Observed on the console 2026-11-30 (Air Paint: bgimage 1 the
    // rainbow, bgimage 2 the heart): the rainbow once, right after the theme's first application, then the heart on
    // four boots, over eight minutes, after a re-apply and after a Background change - never by the hour, which is the
    // rule this replaced (it made captures depend on the wall clock). audit/FIDELITY-WIDER-REFS-2026-11-30.md.
    const QImage& themeBackground() const {
        if(theme_.backgrounds.size()>1)return theme_.backgrounds.last();
        return theme_.background;
    }
    const QVector<QImage>& themeBackgrounds() const { return theme_.backgrounds; }
    const QImage& themeNotification() const { return theme_.notification; }
    const QHash<QString,P3t::Pointer>& themePointers() const { return theme_.pointers; }
    const QByteArray& themeSceneBytes() const { return theme_.sceneBytes; }
    QImage themeIcon(const QString& id) const { return id.isEmpty()?QImage{}:theme_.icons.value(id); }
    // The theme's pinned month palette (P3t color selection 1..12), or 0 = follow the real month / no theme colour.
    int themeColorMonth() const { return theme_.color>=1 && theme_.color<=12?theme_.color:0; }
    bool fullscreen() const { return preferences_.value("display/fullscreen").toBool(); }
    bool photoFill() const { return preferences_.value("photo/fit").toInt()==1; }
    // Photo Gallery floor brightness level 0..5 (gallery_floor.h; 0 = Normal, the firmware's FLOOR_BRIGHTNESS_TYPE0).
    int galleryFloorBrightness() const { return preferences_.value("photo/floorBrightness").toInt(); }
    bool photoOpen() const;
    // Photo Gallery hand-off: the Photo library folder preference as the gallery's root (empty when none is set), and the
    // viewer over one pile's files. galleryIndex() is the file the viewer is on (kept after it closes).
    QStringList photoLibraryRoots() const;
    QString dataDirectory() const { return dataDirectory_; }
    // The rows of every Settings sub-page, built the way openSettings builds them but pushed nowhere: the idle text prewarm
    // reads their titles and help text so the first open of a page finds its glyph tiles already in the atlas.
    QVector<Entry> settingsPageRowsForWarm();
    void openGalleryPhotos(const QStringList& paths,int index,bool slideshow);
    QVector<Playlist> photoPlaylists() const { return playlists_.list(QStringLiteral("photo")); }
    int galleryIndex() const { return galleryIndex_; }
    // The gallery found no photos: the console's own message page (msg_error_no_image).
    void galleryMessage(const QString& text);
    // Network > Phone Remote (D11): the paired LAN remote; the view connects its keyRequested/psRequested signals.
    PhoneRemote& phoneRemote() { return phoneRemote_; }
    bool slideshowActive() const { return slideshow_.isActive(); }
    // The console's busy state (audit DIALOGS-FIRMWARE 2.8 page_busy; FIDELITY-BEHAVIOUR N10/N12/X5).
    // True from the moment a list scan is asked for until its rows land, and while a settings write's
    // proceed stage holds the page. Navigation is refused while it is true (N11: the console does not treat
    // Left/Right as a cancel), and View draws page_busy from this one flag.
    bool busy() const { return loading_ || busy_; }
    // A confirmed Restart, Sleep or Turn Off puts up a message page (the existing surface that replaces the
    // list) with one line saying what was asked for, until the request takes effect (the process ends, the
    // PC resumes) or is given up on. holdPowerPage() raises it, releasePowerPage() drops it if it is still
    // the page on screen; the real request runs after a short lead so the page is drawn first.
    // XMB_POWER_DRY_RUN=1 never acts and releases the page after a short hold.
    void holdPowerPage(const QString& title,const QString& text);
    void releasePowerPage(const QString& why);
    QString status() const { return status_; }
    // The determinate form of the busy page: 0..1 while the operation publishing it knows its total, -1
    // (the default) for the indeterminate wait page the console frame shows.
    double busyProgress() const { return busyProgress_; }
    // The D8 busy_icon sweep, 0..1 per turn. -1 draws no ring: the measured wait page has none and
    // page_busy's children carry no rect in the RCO, so no frame can place one. When a file operation
    // publishes a phase (>= 0) the ring turns once a second off busyClock_ (a stated fit: the sweep rate
    // has no console frame), which is the indeterminate copy/delete wait's ring.
    double busySpinnerPhase() const {
        if(busySpinnerPhase_ < 0.) return -1.;
        if(!busyClock_.isValid()) return 0.;
        return double(busyClock_.elapsed() % 1000) / 1000.;
    }
    qint64 mediaPosition() const;
    qint64 mediaDuration() const;
    // Whether the control matrix offers its Chapters slot: a Jellyfin video with at least two server chapter marks
    // (videopanel::chapterSelectorVisible). A local file never does.
    bool chapterSelectorVisible() const;
    int mediaChapterCount() const { return int(mediaChapters_.size()); }   // chapter marks of the open title (Jellyfin only), 0 = none
    bool mediaPaused() const;
    bool videoOpen() const;
    // A video item is open but the player has not reported its video track yet (a local file still loading,
    // a Jellyfin stream still resolving): the load card is the video card, not the music player's.
    bool videoPending() const;
    bool mediaSeekable() const;
    // The video control panel's selector buttons. "audio" and "subtitle" open the console-titled lists, "extras" the
    // native-only panel. Returns the sentence to show instead when there is nothing to choose (the container's
    // msg_error_no_audio / msg_error_no_subtitle plus this build's reason), empty when the panel opened.
    QString openMediaOption(const QString& key);
    // The console's information page (videoplayer_information_page): the last audio/subtitle choice, for the view to
    // show for a moment. `serial` changes with every new choice.
    // The stream's codec facts for the Display information bar: what the player (a local file) or the server's
    // MediaStreams (Jellyfin) report; a field it does not report stays empty or zero.
    struct MediaCodecInfo { QString video,audio; int channels=0,audioKbps=0,videoKbps=0; };
    MediaCodecInfo mediaCodecInfo() const;
    int playerInfoSerial() const { return playerInfoSerial_; }
    const QString& playerInfoIcon() const { return playerInfoIcon_; }
    const QString& playerInfoText() const { return playerInfoText_; }
    void openMediaInformation();
    void togglePhotoFill();
    void cyclePhotoInterval();
    int photoInterval() const { return preferences_.value("photo/interval").toInt(); }
    void seekMedia(qint64 delta);
    QString appRegistryPath() const;
    void noteActivity() { touch(); }
    qint64 idleMilliseconds() const { return idleTimeOverride_>=0?idleTimeOverride_:activity_.elapsed(); }
    void setIdleTimeOverride(qint64 milliseconds) { idleTimeOverride_=milliseconds;emit changed(); }
    int screensaverMinutes() const { return preferences_.value("display/screensaverMinutes").toInt(); }
    bool idleDisplayAllowed() const;
    bool mediaOpen() const { return mediaOpen_; }
    // The Play Next Episode prompt while its countdown runs (audit/JELLYFIN-PLAYER.md), empty otherwise. Cross plays now, Circle cancels.
    QString nextEpisodePrompt() const;
    double mediaSpeed() const { return mediaSpeed_; }
    QString mediaTitle() const { return mediaTitle_; }
    // ---- Music player page (audit/MUSIC-PLAYER.md): the tags the full-screen page draws ----------------
    // Title / artist / album are the loaded track's own tags, each empty when untagged (mediaTitle() keeps
    // its "title - artist" form for the other surfaces); the cover is the embedded picture or a folder.jpg /
    // cover.jpg beside the file, null when neither exists (the page then draws tex_default_music_cover).
    QString mediaTrackTitle() const;
    QString mediaArtist() const { return mediaArtist_; }
    QString mediaAlbum() const { return mediaAlbum_; }
    // Synced lyrics of the playing Jellyfin song (audit/MUSIC-PLAN-2026-11-16.md): the line the position is on, and the one after it.
    // Empty when the server has none, they are not timed, or the line is an instrumental gap.
    QString mediaLyricCurrent() const;
    QString mediaLyricNext() const;
    const QImage& mediaCoverArt() const { return mediaCover_; }
    // PCM tap behind the Visual Player (audit/MUSIC-PLAYER.md): levels of the music QMediaPlayer's own decoded audio.
    MusicTap* musicTap() const { return musicTap_.get(); }
    QString mediaCodec() const;           // lower-case suffix of the playing file ("mp3", "wav"), empty when unknown
    int mediaTrackNumber() const;         // 1-based queue position, 0 when no queue
    int mediaTrackCount() const;
    bool mediaShuffle() const;
    QString mediaProvider() const { return jellyfinQueue_?QString("Jellyfin"):QString("Local"); }
    QString mediaPlayMethod() const { return jellyfinQueue_?jellyfinPlayback_.playMethod:QString{}; }
    const JellyfinPlayback& jellyfinPlayback() const { return jellyfinPlayback_; }
    bool jellyfinVideoSelected() const;
    JellyfinClient& jellyfinClient() { return jellyfin_; }
    QString mediaQueueSummary() const;
    int mediaRepeatMode() const;
    void skipMedia(int direction);
    void cycleMediaRepeat();
    void toggleMediaShuffle();
    void horizontal(int delta);
    void vertical(int delta);
    // ---- The writable-row chain (audit/SETTINGS-FIRMWARE.md 4; FIDELITY-BEHAVIOUR I77) ----------------
    // In the console a settings write is a chain, not a frame: the row's own page (page_*_top) -> an ask
    // page (*_ask) -> the proceed page (*_proceed) while the write runs -> the result page (*_finish). This
    // build committed and popped in one frame. The chain below runs the same three stages on the surfaces
    // this app already draws - Ask is the two-answer box (D1), Proceed is the page_busy state, Finish is the
    // page message (D3/D4) - and every sentence is read from sysconf_plugin where that plugin has one.
    // The key is exposed so a scripted run (and the capture sidecar's reader) can name what is on screen.
    QString settingsWriteKey() const { return settingsWrite_.key; }
    QString settingsWriteResult() const { return settingsWrite_.result; }
    // ---- Media: the Display key (audit/MEDIA-PANELS-FIRMWARE.md 3.4/3.6; FIDELITY-BEHAVIOUR I48) -------
    // The video container labels SELECT "Display" (msg_display_display_with_icon ends in U+F88E, and
    // friendim_plugin's msg_select_gaiji is the same code point). This flag is that state: START and the
    // in-player chrome keep the time bar and the hint strip up while it is set. View draws from it.
    bool mediaDisplayPinned() const { return mediaDisplayPinned_; }
    void toggleMediaDisplay();            // SELECT: pin/unpin the player's own display
    // The photo viewer's rotate pair. The console puts Rotate Left/Right on the viewer's own control
    // panel (audit/MEDIA-PANELS-FIRMWARE.md 6.2, the same panel's Up/Down/Left/Right are the cursor
    // buttons), and this build does not draw that panel; the native keyboard keeps the function on Q/E
    // and the script's ROTATELEFT/ROTATERIGHT tokens. Up/Down no longer rotate (BEHAVIOUR-GAP-AUDIT A32).
    void rotatePhoto(int delta);
    // The photo viewer's control panels (photo_panel.h): the open photo's file, Set as Wallpaper behind the console's
    // own overwrite question, and the slideshow's Stop / Speed / Repeat.
    QString photoPath() const { return photoPath_; }
    void setPhotoAsWallpaper();
    void stopSlideshow();
    void setSlideshowIntervalMs(int ms);
    bool photoRepeat() const;
    void togglePhotoRepeat();
    void activate();
    void back();
    void chooseLibrary(const QString& folder);
    void togglePlayback();
    void chooseWallpaper(const QString& file);
    void chooseTheme(const QString& file);
    void setSystemName(const QString& name);
    void setFullscreen(bool enabled);
    void refreshDirectory();
    void refreshContent();
    void importApps(const QString& file);
    void authenticateJellyfin(QUrl server,QString username,QString password);
    void cancelJellyfinSignIn();
    // ---- In-XMB Jellyfin sign-in (audit/JELLYFIN-NATIVE.md) ----
    // A real page in the existing page/column model, pushed where the shell used to open a modal Qt dialog:
    // rows Server URL, Username, Password, Sign In, Cancel. Cross on a field asks the view for the on-screen
    // keyboard (masked for the password), Submit sends the request, Cancel leaves the page and aborts an
    // in-flight one. The values live in this process's memory only - nothing is written to disk and no log
    // line carries them.
    void openJellyfinSignInPage(QUrl server);
    bool jellyfinSignInOpen() const;    void setJellyfinSignInField(const QString& field,const QString& value);
    void submitJellyfinSignIn();
    void cancelJellyfinSignInPage();
    QString jellyfinSignInServer() const { return signInServer_; }
    QString jellyfinSignInUsername() const { return signInUser_; }
    QString jellyfinSignInPassword() const { return signInPassword_; } // masked wherever it is displayed
    // "idle", "signingIn" or "failed" while the page is up; empty when it is not. The state the grab sidecar
    // reports, so a scripted run can check the page without reading pixels.
    QString jellyfinSignInState() const;
    QString jellyfinSignInError() const { return signInError_; }
    // What the page under the cursor is, for the capture sidecar: "jellyfinSignIn", "jellyfinViews",
    // "jellyfinFolder", "downloads", "continueWatching", "steamAccounts", "folder", "page" or "root".
    QString pageKind() const;
    // ---- Users > Steam Account (FIDELITY-BEHAVIOUR U4) -------------------------------------------------
    // The page lists the accounts scanSteamAccounts() reports for the installed client, marks Steam's own
    // active record (or, when the client is signed out, the account its own auto-login marker names), and a
    // selection runs steamSwitchPlanFor()'s two-step handoff: a box per step, then the two launches, then a
    // result page carrying prompt.outcomeText or the real failure. No credential is read, written or logged;
    // nothing starts before both steps are confirmed (SteamSwitchConfirmation).
    void openSteamAccounts();
    // ---- SteamCMD (steamcmd_shell.cpp, audit/STEAMCMD.md) -----------------------------------------------
    // Installs, updates and validates Steam games with Valve's SteamCMD instead of handing them to the client window.
    // The XMB collects the user name, the password and the Steam Guard code on its own keyboard (masked), writes them
    // to SteamCMD's stdin and nowhere else, and keeps nothing: SteamCMD caches its own login token.
    void openSteamCmdPage();
    void activateSteamCmd(const Entry& entry);
    bool steamCmdBack();                                   // Circle on a SteamCMD page; true when it handled it
    void steamCmdField(const QString& field,const QString& value);
    bool steamCmdReady() const;                            // steamcmd.exe is found and an account name is saved
    void steamCmdStartJob(const QString& appId,const QString& title,int kind,const QString& explicitLibrary={});
    void steamCmdPump();
    bool hasSteamCmdJobsToToggle(bool paused);
    void setSteamCmdJobsPaused(bool paused);
    QVector<Entry> steamCmdJobRows();
    void steamCmdRefreshJobRows();
    void openSaveData(const QString& kind);
    bool steamAccountsOpen() const;
    // The accounts on the open page, for the dump and the scripted check.
    int steamAccountCount() const { return steamAccounts_.size(); }
    // The open Jellyfin page's backdrop, fetched through the authenticated image route. Null unless the
    // page on top is the Jellyfin page that fetched it (a parent page reached with Back, or any non-Jellyfin
    // page, has none). View::syncFocusedBackground() draws it on the focused-art path when the focused row
    // has no background file of its own.
    const QImage& pageBackdrop() const;
    // True while a DPAPI session record exists for this installation (the "stay signed in" opt-in).
    bool jellyfinRemembered() const;
    QString focusedRowId() const;
    QString focusedBackgroundPath();
    void createUser(const QString& name);
    // Rename and delete a local user (Profiles::rename/remove). A name clash shows the firmware's
    // msg_error_other_username_create_pls; delete also drops that user's settings (forgetProfile).
    void renameUser(const QString& id,const QString& name);
    void deleteUser(const QString& id);
    // Playlists (playlists.h): create from the keyboard's name, with playlist_plugin's own error strings.
    void createPlaylist(const QString& type,const QString& name);
    // The two-pane playlist editor's data (View::drawPlaylistEditor). Items are the playlist's file paths in
    // order; libraryFiles is every local file of the playlist's kind under the chosen library folders, sorted
    // by name and bounded. The three edits save through PlaylistStore at once and refresh any open playlist page;
    // a failure is returned, not shown, so the editor can say it on its own surface.
    bool playlistInfo(const QString& id,QString* name,QString* type,QStringList* items) const;
    QStringList playlistLibraryFiles(const QString& type) const;
    PlaylistStore::Result playlistEditAdd(const QString& id,const QStringList& paths,int* added);
    PlaylistStore::Result playlistEditMove(const QString& id,int from,int to);
    PlaylistStore::Result playlistEditRemove(const QString& id,int index);
    QString playlistResultText(PlaylistStore::Result result) const;
    int userCount() const { return int(profiles_.profiles().size()); }
    // PS button (DualSense/DualShock over HID, keyboard substitute): a tap shows the controller indicator
    // and returns focus to the XMB; a hold opens the system menu the console shows (captured in RPCS3:
    // Turn Off the System / Turn Off the Controller, plus Quit Game while a title runs).
    void psTapped();
    void psHeld();
    bool psMenuOpen() const { return psMenu_; }
    int psMenuSelection() const { return psSelection_; }
    QStringList psMenuItems() const;
    void psMenuMove(int delta);
    void psMenuActivate();
    void psMenuClose();
    void psMenuBack();               // Circle: back out of the confirm step first, then close (FIDELITY-BEHAVIOUR P7)
    bool psMenuConfirmingOff() const { return psConfirmOff_; }
    // True in appliance (--kiosk) mode, where a confirmed Turn Off the System shuts the PC down (main.cpp); false elsewhere,
    // where the XMB only quits. Read from the kiosk screen setSetupContext() was given (-1 outside kiosk): no second flag.
    bool kioskMode() const { return setup_.kioskDisplay>=0; }
    // Desktop Mode: while the XMB is hidden the idle Auto-Off must not blank a display the user is using. Leaving
    // it counts as activity. keepMusicInDesktop() is the desktop/keepMusic preference (default on).
    void setDesktopMode(bool on);
    bool desktopMode() const { return desktopMode_; }
    // ---- First-run setup (setup_shell.cpp, D8; audit/FIRST-RUN.md) ----
    // main.cpp tells the shell which dev_flash this run loaded (and whether it is usable) and which screen --kiosk uses,
    // then calls beginSetup() when no <data>/setup.json says completed (or --first-run). The sequence is a stack of ordinary
    // pages, so the pad reaches it through the same horizontal/vertical/activate/back path as every other page.
    void setSetupContext(const QString& devFlashRoot,int kioskDisplay);
    // Steam background mode (audit/STEAM-HIDDEN.md): in kiosk mode main.cpp asks for the hidden Steam client to be up
    // before the first game needs it. Runs once the library scan has found Steam; does nothing when the mode is off.
    void startSteamClientInBackground();
    // Scripted runs only (--script STEAMDL=<appid>): the same path the Download row takes.
    void scriptSteamDownload(const QString& appId){QString why;const bool hide=steamHideActive(&why);qInfo().noquote()<<"script: steam download"<<appId<<"hide active:"<<hide<<why;startSteamClientDownload(appId,QStringLiteral("Script download %1").arg(appId),false);}
    void beginSetup(bool forced);
    QString desktopHotkey() const { return preferences_.value("desktop/hotkey").toString(); }
    bool keepMusicInDesktop() const { return preferences_.value("desktop/keepMusic").toBool(); }
    // D9 part 2: the two HDMI-CEC preferences (both default off; the rows are unavailable without cec-client).
    bool cecTvOnAtStart() const { return preferences_.value("cec/tvOnAtStart").toBool(); }
    bool cecStandbyOnTurnOff() const { return preferences_.value("cec/standbyOnTurnOff").toBool(); }
    // Controller-driven desktop (desktop_pad.h): desktop/controllerMouse (default on) and desktop/pointerSpeed (1-5, default 3).
    bool desktopControllerMouse() const { return preferences_.value("desktop/controllerMouse").toBool(); }
    int desktopPointerSpeed() const { return preferences_.value("desktop/pointerSpeed").toInt(); }
    bool setDesktopControllerMouse(bool on);
    // Pauses a playing video or (when music is not kept) any playback; returns what it did, for the log.
    QString pauseMediaForDesktop();
    // ---- In-game XMB (plan F5, audit/INGAME-XMB-DESIGN.md steps 1-3) ----
    // titleRunning(): our QProcess is running, or Steam has confirmed the title is running (not a pending handoff).
    // runningTitle() is its name;
    // lastTitle() keeps it past the end of the process so the quit message can still name it. runningTitlePid() is
    // the tracked process id (0 for a Steam title, which is not our process). inGame(): the XMB was raised over the
    // running title by the PS button, so the in-game column set, the dimmed backdrop and "Back to Game Screen"
    // apply. setInGame() inserts or removes the firmware's in-game-only rows; the shell clears it when the title ends.
    bool titleRunning() const;
    // True from the moment a launch is handed off until the title is gone, including a Steam hand-off that has not shown a window
    // yet (Steam may be waiting for the owner on an EULA or update prompt). The kiosk focus guard stands down for all of it.
    bool launchInProgress() const { return gameRunning(); }
    // True once the XMB has deliberately brought a Steam sign-in window forward (the owner must answer it): the kiosk focus
    // guard in main.cpp then stops reclaiming the foreground. audit/KIOSK-FOCUS.md.
    bool steamSignInRaised() const { return steamSignInRaised_; }
    QString runningTitle() const { return gameTitle_; }
    QString lastTitle() const { return gameTitle_.isEmpty()?quitTitle_:gameTitle_; }
    quint32 runningTitlePid() const;
    bool runningTitleIsSteam() const { return !steamGameId_.isEmpty(); }
    // True while the tracked process is RPCS3 (launched from the Game column's own title rows through the emulator
    // path), as opposed to an imported app/emulator. Step 8 needs the distinction: RPCS3 owns its own Home Menu on a
    // PS press, exactly as Steam owns its Guide.
    bool runningTitleIsRpcs3() const { return gameIsRpcs3_; }
    bool inGame() const { return inGame_; }
    // PS-tap arbitration (INGAME-XMB-DESIGN step 8): when the owner leaves the tap to the launcher (input/psArbitration
    // = "launcher"), the XMB ignores a PS tap over an RPCS3 or Steam title so their Home Menu / Guide gets it; a hold
    // still opens the XMB's system menu. Imported apps and emulators have no launcher PS handling and are unaffected.
    bool launcherOwnsPsTap() const;
    void setInGame(bool on);
    // Quit Game (the PS menu row and the in-game rows): impose_plugin:msg_game_quit_ask, Yes -> quitRunningTitle().
    // The launch cover (launch_cover.h, audit/GAME-LAUNCH-FADE.md): black over the XMB's monitor while a title starts.
    // The anchor is the XMB's top-level window (main.cpp). A press while it holds black fades it out and is consumed.
    void setLaunchCoverAnchor(std::function<QWidget*()> anchor) { coverAnchor_=std::move(anchor); }
    bool launchCoverPress(const QString& why);
    void requestQuitGame();
    void quitSteamTitle();
    static bool steamFake();
    // ZF2: the in-game "Enter Text" row. The view opens the OSK and delivers the confirmed text (text_entry.h).
    void requestEnterText();
    // ZF1: the pop-up for an elevated window the controller cannot drive (elevation.h). Used by Desktop Mode and the text delivery.
    void notifyElevatedWindow();
    // Cooperative close: WM_CLOSE to the title's windows, a grace period for save-on-exit (XMB_QUIT_GRACE_MS, default
    // 10000), then terminate(), then kill(). Steam titles go through steam.exe +app_stop. Asynchronous.
    void quitRunningTitle();
    // The in-game help line text (xmb_ingame:msg_help_back_to_game, "Back to Game Screen").
    QString inGameHelpText();
    // Triangle options panel for the selected entry (a right-hand panel; the XMB behind it keeps its layout).
    bool optionsOpen() const { return optionsOpen_; }
    // Whether the focused row's firmware class offers the "Triangle : Options" operation guide
    // (audit/FIDELITY-ROOT-BAR.md 6.1 update 3): a user row or a game title. Not "has an item menu".
    bool focusedRowHasOptionHint() const;
    // Let a view-owned surface play a system cue through the shell's one audio player (the music
    // control panel opens with the firmware's message cue; audit MEDIA-PANELS-FIRMWARE 7.2/11.7).
    void playCue(InteractionAudio::Cue cue) { interactionAudio_.play(cue); }
    int optionsSelection() const { return optionsSelection_; }
    const QVector<MenuOption>& options() const { return options_; }
    QString optionsTitle() const { return optionsTitle_; }
    void toggleOptions();          // Triangle: open, or dismiss the whole menu
    void optionsMove(int delta);   // Up/Down inside the panel
    void optionsActivate();        // Cross
    void optionsClose();           // Circle: step back one level, then close
    bool optionsArePlayer() const { return optionsOpen_ && playerPanel_; } // the in-player panel is up
    // True while a second level (Sort By, or Group Content's `By ...`/All list) is up. The settled frame of an
    // open group list (frames/menu-submenu-group-content.png) marks it with a left-pointing chevron beside the
    // focused row's label column: the view draws that from this flag (see the returned view hunk).
    bool optionsNested() const { return optionsNested_; }
    // The list-level rows this build can offer on the selected row: what the item menu's group 0 holds.
    // Exposed so a scripted run can see the structure without reading the panel log.
    QStringList optionsStructure() const;
    // ---- Sidecar subtitles and audio tracks (audit/SUBTITLES.md) ----
    // The subtitle files discovered beside the video being played, the chosen one (index -1 = Off) and
    // the cue under the player's own position. The choice is remembered per file for this session only.
    const QVector<subtitles::Track>& subtitleTracks() const { return subtitleTracks_; }
    int subtitleTrackIndex() const { return subtitleTrackIndex_; }
    QString subtitleFile() const;    // the chosen sidecar path, empty when subtitles are Off
    QString subtitleLabel() const;   // its panel label, empty when Off
    QString subtitleCueText();       // the cue covering mediaPosition(), empty when none is showing
    int subtitleCueNumber();         // 1-based cue number at mediaPosition(), 0 when none
    // The picture of an image track (PGS / VobSub) covering mediaPosition(), or nullptr: none showing, a
    // text track, or the pictures are still being decoded. Valid until the next track change; the view
    // scales its rect from ImageCue::videoSize onto the displayed video rectangle.
    const ImageCue* subtitleImageCue();
    const QVector<AudioTrackInfo>& audioTracks() const { return audioTracks_; }
    int activeAudioTrack() const { return activeAudioTrack_; } // 0-based, -1 = the backend names none
    void chooseSubtitleTrack(int index); // -1 = Off; anything else indexes subtitleTracks()
    void chooseAudioTrack(int index);    // set the track, then verify the backend's own read-back
    // The notification queue: one pop-up at a time, the rest waiting in order behind it (basic_plugins.prx
    // FUN_00008248 / FUN_00004fb8; audit/NOTIFICATIONS.md section 11). The timing is the module's own:
    // a 2100 ms show phase (DAT_00047fcc), then a 3000 ms hold (DAT_00047f9c), taken only if nothing is
    // waiting when the show phase ends; otherwise the pop-up is hidden at once. At most 16 wait behind the
    // one on screen (the module trims the OLDEST waiting entry past 0x10).
    static constexpr qint64 notificationShowMs=2100;
    static constexpr qint64 notificationHoldMs=3000;
    static constexpr int notificationWaitingLimit=16;
    // keepInMessages=false is for transient status echoes (a playback speed change) that are not a message worth
    // an unread count; every other event is also recorded in the Message Box (notification_toast.h).
    void notify(const QString& title,const QString& detail={},const QString& icon={},bool keepInMessages=true);
    // The info bar's message slot: this application's own unread events (there is no PSN to send any other).
    int unreadMessageCount() const { return messageLog_.unread(); }
    const xmb::toast::MessageLog& messageLog() const { return messageLog_; }
    void showReceivedMessages();
    // The Sign-In page's endings: the one truthful failure page and the Forgot-password explanation (psn_shell.cpp).
    void psnSignInFailed();
    void psnForgotPassword();
    const Notification* notification() const { return notifications_.isEmpty()?nullptr:&notifications_.first(); }
    int notificationCount() const { return notifications_.size(); }
    qint64 notificationRemainingMs() const; // of the pop-up on screen, 0 when there is none
    // ---- Game > Manage > Add a Game (add_game_shell.cpp, audit/LOCAL-GAME-ADD.md) ---------------------
    // The controller-driven local-game add flow: browse to an .exe, rename it, attach artwork (browse or an
    // existing metadata path), then save. The draft lives in memory only; nothing is written until Add Game.
    void openAddGamePage();
    bool addGameOpen() const;
    void setAddGameField(const QString& field,const QString& value);
    void chooseAddGameExe(const QString& file);
    void chooseAddGameArtwork(const QString& file);
    void saveAddGame();
    void cancelAddGame();
signals:
    void changed();
    void mediaSeeked(qint64 targetMs);
    // Cross on Photo > Photo Gallery: the view opens the gallery.
    void requestPhotoGallery();
    void mediaFrame(const QImage& frame);
    void requestSystemName(const QString& value);
    void requestTitleText();   // ZF2: open the OSK for text to type into the running title
    void requestQuit();
    // The XMB window should be put back in front (a hidden Steam window had been on top).
    void foregroundRequested(const QString& reason);
    void requestUpdateRestart();
    // Desktop Mode (INFERRED rows; audit/DESKTOP-MODE.md): main.cpp owns the window, the tray and the ways back.
    void requestDesktop();
    void requestExitToDesktop();
    // Setup chose a new dev_flash (or Finish after choosing one): main.cpp restarts the process so the firmware loads.
    void setupRestartRequested();
    void psTapIndicator();
    void requestNewUser();
    // The PSN column's Sign In row: the view opens the older firmware's Sign-In page (psn_pages.h).
    void requestPsnSignIn();
    // Information on a user row: the name page in rename mode, prefilled with the current name.
    void requestRenameUser(QString id,QString name);
    // Create New Playlist: the view asks for the name with the XMB keyboard, then calls createPlaylist().
    void requestPlaylistName(QString type);
    // Edit on a playlist: the view opens the two-pane editor on that playlist id.
    void requestPlaylistEdit(QString id);
    void requestImportApps();
    void requestArtworkSettings();
    void requestJellyfinSignIn(QUrl server);
    void jellyfinSignInFinished(bool success,QString error);
    // Cross on a sign-in field: the view opens the on-screen keyboard on `initial` and returns what the user
    // accepted through Shell::setJellyfinSignInField. `masked` makes the keyboard compose dots.
    void requestJellyfinFieldEdit(QString field,QString title,QString initial,bool masked);
    void requestInGameScreenshot();
private:
    QVector<ReleaseSource> releaseSources_;
    QHash<QString,QString> releaseLocalPaths_;
    QHash<QString,QImage> releaseArt_;
    QHash<QString,quint64> releaseArtPageIdentity_;
    QHash<QString,quint64> releaseArtRequestGeneration_;
    QHash<QString,QString> releaseArtRequestResource_;
    QSet<QString> releaseRawgArt_;
    QSet<QString> releaseArtRequested_;
    QSet<QString> activePendingInstallerIds_;
    std::unique_ptr<RawgArtwork> releaseArtwork_;
    // Dedicated RAWG client for the native game-detail lookup (separate from the
    // artwork client, so a detail fetch never contends with the art queue's own client).
    std::unique_ptr<RawgClient> rawgDetails_;
    int gameDetailDepth_=-1;      // pages_.size() when the detail lookup began (stale guard)
    QString gameDetailTitle_;     // the title whose RAWG id/details are in flight
    quint64 rawgDetailPageIdentity_=0;
    quint64 rawgDetailRequest_=0;
    bool releaseFeedsRefreshing_=false;
    quint64 releaseSourcesGeneration_=0;
    quint64 pageIdentityCounter_=0;
    quint64 releaseArtFixtureOpenCount_=0;
    quint64 releaseArtRequestCounter_=0;
    quint64 hydraPageGeneration_=0;
    QVector<PopularTitleGroup> genreGroups_;   // the grouped hot snapshot behind Browse by Genre (reused on selection)
    bool gameArtHooked_=false;
    void refreshReleaseSources(const QUrl& importUrl={});
    void refreshGameFeeds();
    void rebuildReleaseSources();
    void openReleaseSource(const QString& slug);
    void activateRelease(const Entry& entry);
    void requestReleaseArt(const Entry& entry,const IndexedRelease& release,const QUrl& sourceUrl);
    void openDownloadManager();
    void editDebridToken();
    // Settings > Network Settings > API Keys (api_keys_shell.cpp). The key itself never reaches a row, a message, a log or a dump.
    void openApiKeys();
    void openApiKey(const QString& slug);
    void refreshApiKeyPages();
    void editApiKey(const QString& slug);
    void setApiKeyFromField(const QString& slug,const QString& value);
    void confirmClearApiKey(const QString& slug);
    void afterApiKeyChanged(const QString& slug,bool saved);
    void noteApiKeyOwnedResult(qsizetype gameCount,const QString& error);
    void saveDebridToken(const QString& token);
    void editFlareSolverrUrl();
    void saveFlareSolverrUrl(const QString& url);
    void openGameSearch(const QString& scope={});
    void openBrowseGames(bool forceRefresh=false);
    void openBrowseGenres(bool forceRefresh=false);
    void openGenre(const QString& genre);
    void openHydraSources();
    void openHydraSource(const QString& sourceIndex,const QString& sourceName);
    void retryHydraPage();
    // The per-profile ranked-catalogue cache directory, empty when the opt-in pref is off (default).
    QString hydraCatalogueCacheDir() const;
    void openDownloadHub();
    void openManageHub();
    void openPendingInstallers();
    void openPendingInstaller(const QString& id);
    void installPendingInstaller(const QString& id,const QString& destination);
    void verifyPendingInstaller(const QString& id,const QString& executable={});
    // Visible installer run (release_shell.cpp, the Installing panel): the real installer as a tracked child window plus an
    // XMB panel fed only by observable facts (process state, the /LOG file, the destination folder's size).
    struct InstallerRun;
    std::shared_ptr<InstallerRun> installerRun_;
    void installPendingInstallerVisible(const QString& id,const QString& destination);
    void startVisibleInstaller(const QString& id,const QString& canonical,const QString& destination);
    void openInstallerPanel();
    void pollInstallerLog();
    void refreshInstallerPanel(bool rebuild);
    void installerTick();
    void installerClosePressed();
    void installerForceConfirmed();
    void installerFinished(int code,bool crashed);
public:
    // True while a visible installer runs: the idle auto-close and the display idle must not act behind it.
    bool installerRunning() const;
private:
    // Add a Game (add_game_shell.cpp): the page rows, the in-place rebuild, the activation dispatch and close.
    QVector<Entry> addGameRows() const;
    void refreshAddGamePage();
    void activateAddGame(const Entry& entry);
    void closeAddGamePage();
    void runGameSearch(const QString& query,const QString& scope);
    void pickGameResult(int index);
    void openGameDetails(const GameResult& game,const QImage& artwork={});
    void openGameSources(const GameResult& game);
    void openGameSourcesResolved(const GameResult& game);
    void pickGameSource(const QString& value);
    void beginGameConfirm(const QString& title,const GameSourceOption& option);
    void confirmGameDownload();
    void beginGameDownload(const QString& title,const GameSourceOption& option);
    void completeGameDownload(const QString& drive);
    void fetchGameArtwork(const QString& id,const QString& title);
    void requestGamePageArt();
    // RAWG metadata for the native game-detail page: resolves the
    // game's RAWG id from its title by a conservative search match, then fetches the
    // full detail document. No key -> no network; the lookup is async and dropped on
    // navigation (a stale-response guard on page identity and request token).
    void requestGameDetails(const QString& title);
    Assets& assets_;
    std::unique_ptr<class NotifyOverlay> notifyOverlay_;
    Preferences preferences_;
    MediaLibrary library_;
    InteractionAudio interactionAudio_;
    Profiles profiles_;
    SpotifyClient spotify_;
    quint64 spotifyRequest_=0,spotifyPlaylistsRequest_=0,spotifyDevicesRequest_=0,spotifyCommandRequest_=0;
    QVector<SpotifyPlaylist> spotifyPlaylists_;
    SpotifyNowPlaying spotifyNowPlaying_;
    QTimer spotifyPoll_;   // re-reads Now Playing every 5 s while a Spotify page is open (playback started elsewhere shows up)
    // "This PC": the Spotify desktop app on this computer as the Connect speaker other devices play to.
    // State 0 unknown, 1 listed on the account (ready), 2 app not running, 3 running but not on the account's device list.
    quint64 spotifyDeviceProbe_=0; int spotifyPollTicks_=0;
    QString spotifyThisPcId_; int spotifyThisPcState_=0;
    void probeSpotifyThisPc();
    void activateSpotifyThisPc();
    QString spotifyPendingContext_,spotifyPendingOffset_,spotifyPendingTitle_,spotifyCommandNote_,spotifyCommandDetail_;
    QStringList spotifyPendingUris_;
    int spotifyPendingPosition_=-1;      // context offset by position when no track uri is chosen
    int spotifyPendingShuffle_=-1;       // -1 leave shuffle alone; 0/1 set it once the play is accepted
    int spotifyAfterPlayShuffle_=-1;
    QString spotifyPlayDevice_;
    QHash<QString,QImage> spotifyArt_;   // cover art by URL, already cropped square for the icon box
    QSet<QString> spotifyArtRequested_;
    void applySpotifyArt();
    void startSpotifyPlaylist(const Entry& entry,bool shuffle);
    void initSpotify();
    void openSpotify();
    void openSpotifyList(const QString& kind,const QString& id,const QString& title,const QString& contextUri);
    void startSpotifyPlay(const Entry& entry);
    void spotifyPlayOn(const QString& deviceId,const QString& deviceName);
    void refreshSpotifyRoot();
    QVector<Entry> spotifyRootRows();
    bool activateSpotify(const Entry& entry);
    DlnaClient dlna_;
    QVector<DlnaServer> dlnaServers_;
    quint64 dlnaRequest_=0,dlnaPhotoRequest_=0;
    bool dlnaScanning_=false;
    QString dlnaScanTitle_;   // the scan row's own title: the heading of the "not found" page, as the console titles it
    QString dlnaKind_;                         // the column the scan was started from: music, video or photo
    QNetworkAccessManager* dlnaNetwork_=nullptr; // server photos (bounded download, then the photo viewer)
    void initDlna();
    bool activateDlna(const Entry& entry);
    void openDlnaFolder(int server,const QString& objectId,const QString& title);
    void openDlnaPhoto(const Entry& entry);
    QHash<QString,SteamActivity> steamActivity_;
    TailscaleClient tailscale_;
    TailscaleStatus tailscaleStatus_;
    bool tailscaleHave_=false,tailscaleLoading_=false;
    QString tailscaleError_;
    QTimer* tailscaleTimer_=nullptr;   // refreshes the status every 10 s while a Tailscale page is open
    void initTailscale();
    bool activateTailscale(const Entry& entry);
    QString tailscaleSummary() const;
    QVector<Entry> tailscaleRows(const QString& kind) const;
    void refreshTailscalePages();
    WolClient wol_;
    QVector<WolDevice> wolDevices_,wolCandidates_;
    QStringList wolErrors_;
    QHash<QString,bool> wolOnline_;
    QHash<QString,QString> wolWaking_;
    HomeAssistantClient ha_;
    QVector<HaEntity> haEntities_;
    QVector<HaGroup> haGroups_;
    quint64 haRequest_=0;
    QString haError_;
    void initHome();
    bool activateHome(const Entry& entry);
    bool activatePsn(const Entry& entry);
    void openPsnPage(const QString& which);
    // Folder browser: Choose Media Folder and the empty Video, Music and Photo Library rows (folder_browse_shell.cpp).
    void openFolderBrowser();
    void openFilePicker(const QString& picker,bool replaceChoices=false);   // "wallpaper" or "theme": the folder browser in file mode
    bool activateBrowse(const Entry& entry);
    bool browseUp();
    QVector<Entry> browseRows(const QString& path) const;
    void browseGo(const QString& path,const QString& focusPath);
    QVector<Entry> wolRows(const QString& kind) const;
    QVector<Entry> haRows(const QString& kind) const;
    void refreshWolPages();
    void refreshHaPages();
    void reloadWolDevices();
    bool addWolDevice(const QString& mac,const QString& host);
    // Delete on a local media file (file_ops.h): to the Recycle Bin, only inside the user's chosen library folders.
    FileOperations fileOps_;
    quint64 fileOpsRequest_=0;
    QStringList libraryRoots() const;
    QString deleteRefusal(const Entry& entry);
    void deleteLocalFile(const Entry& entry);
    // Multi-select copy/delete (BEHAVIOUR-GAPS 5).
    void startMultiSelect(const QString& kind);
    void exitMultiSelect();
    void toggleMarked(const Entry& entry);
    void buildMultiSelectOptions();
    QStringList markedSources() const { return QStringList(checkedIds_.values()); }
    void openCopyDestinations(const QString& here,const QStringList& sources);
    void runPluralDelete();
    QStringList copyTargets_;   // the destinations the open Copy level lists, by MenuOption::index
    QString copySource_,copyTitle_;
    QString fileOpsKind_;       // "copy" or "delete": what the request in flight is
    // Multi-select copy/delete (BEHAVIOUR-GAPS 5): Cross marks the focused local file, Triangle opens the
    // decide menu, OK fans checkedIds_ (entry ids = file paths) into fileOps_. The view owner's check/count
    // indicator on the rows is a separate fence; until it lands the count is the status line.
    bool multiSelect_=false;
    QString multiSelectKind_;   // "copy" or "delete": what the plural command will do
    QSet<QString> checkedIds_;
    bool copyPlural_=false;     // the Copy destination level fans the marked set, not copySource_
    WeatherClient weather_;
    WeatherReport weatherReport_;
    QString weatherError_;
    void initWeather();
    bool activateWeather(const Entry& entry);
    QString weatherSummary() const;
    QVector<Entry> weatherRows() const;
    void refreshWeatherRows();
    PhoneRemote phoneRemote_;
    void initPhoneRemote();
    void activatePhoneRemote(const Entry& entry);
    void activateSystemUpdate(const Entry& entry);
    void activateControllerDriver(const Entry& entry);
    void activateGpuVsync(const Entry& entry);   // gpu_vsync_shell.cpp
    // Controller mode (audit/CONTROLLER-MODE.md): the virtual Xbox pad exists only between controllerLaunch() and controllerEnd().
    bool controllerLaunch(const QString& appId,const std::function<bool()>& start);
    void controllerEnd(const char* why);
    void controllerTick();
    controller::Override controllerOverride(const QString& appId) const;
    void initWifi();
    void activateWifi(const Entry& entry);
    void setWifiPassphrase(const QString& passphrase);
    QString wifiPendingSsid_;   // the network whose passphrase the keyboard is collecting
    void activateBluetooth(const Entry& entry);
    // ---- First-run setup (setup_shell.cpp) ----
    struct SetupState {
        bool active=false;
        int baseDepth=0;                 // pages_.size() before the first setup page; Finish returns to it
        QString devFlash;                // the dev_flash this run loaded
        bool firmwareOk=false;           // it passes setup::checkFirmware
        QString chosenFlash;             // a different folder chosen this session, saved to xmb-config.json
        int kioskDisplay=-1;             // --display of this run, -1 when none
        QString browseKind;              // "firmware", "photo", "music" or "video" while a folder chooser is open
        QString browsePath;              // the folder the chooser lists ("" = the drive list)
        bool capturing=false;            // the pad test is swallowing navigation
        QString lastInput;               // the last navigation input the shell saw
        QElapsedTimer idle;              // time since the last input while capturing
        QString heldText;                // the live "held now" text last drawn
        QString padList;                 // detected controllers, refreshed every 2 s
        QElapsedTimer padListAge;
        QTimer* timer=nullptr;
    } setup_;
    void activateSetup(const Entry& entry);
    bool setupCaptureInput(const QString& label);   // true = swallowed by the pad test
    bool setupHandleBack();                          // true = Circle on the Welcome page was handled
    QString setupStepOfTopPage() const;
    void setupPush(const QString& step);
    void setupNext();
    void setupRefresh();
    void setupFinish(bool skipped);
    void setupOpenChooser(const QString& kind,const QString& start);
    void setupChooserList();
    void setupUseFolder(const QString& folder);
    void setupDownloadFirmware();   // "Download from Sony": fetch the PUP, verify + unpack into <data>/dev_flash
    void setupPadTick();
    void setupText(const QString& field,const QString& value);   // the OSK result for "setup:path"
    QVector<Entry> setupRows(const QString& step);
    QStringList setupOrder() const;
    SelfCheck* systemCheck_=nullptr;
    void openSystemCheck();   // localconfig.vdf's LastPlayed / Playtime per app (steam_activity.h)
    void spotifyCommand(OptionCommand command);
    PlaylistStore playlists_;   // the active user's playlists (playlists.h); reopened on a user switch
    QString dataDirectory_,steamRoot_,steamId_;
    QVector<ContentApp> contentApps_;
    // The Add a Game draft (add_game_shell.cpp): held in memory until saved; addGameTitleEdited_ stops a
    // second executable pick from overwriting a name the user already typed.
    ContentApp addGameDraft_;
    bool addGameTitleEdited_=false;
    JellyfinClient jellyfin_;
    JellyfinStream jellyfinStream_;
    JellyfinPlayback jellyfinPlayback_;
    // Why the last stream open failed (jellyfin_shell.cpp): what the stream saw, and the diagnostic probe.
    struct JellyfinStreamIssue { int status=0; QString request, detail; bool valid=false; };
    JellyfinStreamIssue jellyfinStreamIssue_;
    quint64 jellyfinProbe_=0;
    QString jellyfinProbePath_, jellyfinPlayerError_;
    JellyfinStreamIssue jellyfinFailedIssue_;
    void reportJellyfinFailure(int probeStatus,const QString& probeDetail,bool probed);
    void beginJellyfinFailureReport(const QString& playerError,const JellyfinStreamIssue& issue,const QUrl& url);
    // The focused item's backdrop (jellyfin_shell.cpp): which item the picture belongs to, each item's backdrop
    // tag, a few decoded pictures, and the debounce in front of a request.
    QString jellyfinBackdropWanted_;
    QHash<QString,QString> jellyfinBackdropTags_;
    QHash<QString,QImage> jellyfinBackdropImages_;
    QStringList jellyfinBackdropOrder_;
    QTimer jellyfinBackdropDebounce_;
    void syncJellyfinBackdrop();
    QString focusedJellyfinBackdropKey(QString& id) const;
    void applyJellyfinBackdrop(const QString& itemId,const QImage& image);
    // Server text subtitles (jellyfin_shell.cpp): each text stream becomes a subtitle track keyed
    // "jellyfin:<item>#<stream index>", filled when its SRT arrives; a failed fetch keeps its reason.
    QHash<quint64,int> jellyfinSubtitleRequests_;   // request -> stream index
    QHash<int,QString> jellyfinSubtitleErrors_;     // stream index -> why it cannot be shown
    QString jellyfinSubtitleKey(int streamIndex) const {
        return QStringLiteral("jellyfin:%1#%2").arg(jellyfinPlayback_.itemId).arg(streamIndex);
    }
    void requestJellyfinSubtitles();
    // Image streams: a PGS stream is fetched as .sup when chosen and drawn by the client; any other image
    // codec (or a PGS stream the server would not deliver) is offered as a server burn-in, remembered per
    // item for this session (item id -> stream index and codec).
    QHash<QString,QPair<int,QString>> jellyfinBurnIn_;
    static bool jellyfinPgsCodec(const QString& codec);
    void chooseJellyfinBurnIn(int streamIndex);   // -1 = stop burning in (re-open without it)
    QTimer jellyfinProgress_;
    quint64 jellyfinRequest_=0;
    int jellyfinRequestDepth_=0,jellyfinRootDepth_=0;
    bool jellyfinSigningIn_=false,jellyfinQueue_=false,jellyfinStarted_=false;
    QString jellyfinServiceTitle_,jellyfinRequestedTitle_;
    QUrl jellyfinServiceServer_;      // the registration's URL, for a sign-in page reached after a refused restore
    QHash<QString,bool> jellyfinAudio_;
    QHash<QString,qint64> jellyfinResume_;
    // Player state (audit/JELLYFIN-PLAYER.md): the open title's chapter marks, the server audio stream a title is
    // re-opened with, and the per-title audio/subtitle choice kept in the "media/choices" preference.
    QVector<jfplayer::Chapter> mediaChapters_;
    // Play Next Episode: the lookup in flight after an episode ends, and the countdown once the server named the next one.
    // Series ids and kinds of the rows a queue was built from, so the finished item can be asked about.
    QHash<QString,QString> jellyfinSeries_,jellyfinKinds_;
    struct NextOffer { bool active=false; QString id,title,seriesId,kind; qint64 resumeMs=0; int left=0; } nextOffer_;
    quint64 nextLookup_=0,nextLookupMedia_=0;
    QTimer nextOfferTimer_;
    QElapsedTimer nextOfferClock_;
    bool beginNextEpisodeLookup(const QString& finishedId);
    void startNextOffer(const JellyfinItem& item);
    void playNextOffer();
    void cancelNextOffer();
    void advanceMediaQueue(bool failed,const QString& error);
    void closeMediaPlayback();
    // The watched and favourite toggles (rows keep their old state until the server has agreed) and the flag answers.
    QHash<quint64,QString> userFlagRequests_;
    void toggleJellyfinFlag(const Entry& entry,bool favorite);
    void applyJellyfinFlag(const QString& itemId,int flag,bool value);
    // Playback speed (QMediaPlayer::setPlaybackRate, read back) for the video open now; 1x when nothing is playing.
    double mediaSpeed_=1.0;
    void openSpeedList();
    void chooseSpeed(int index);
    // Embedded subtitle streams of a local file (QMediaPlayer::subtitleTracks): appended to subtitleTracks_ after the sidecars,
    // drawn from the text the player hands to the video sink.
    QString embeddedSubtitleText_;
    int embeddedCueNumber_=0;
    void appendEmbeddedSubtitles();
    void applyEmbeddedSubtitleChoice();
    quint64 jellyfinChapterRequest_=0;
    quint64 jellyfinLyricsRequest_=0;
    QVector<JellyfinLyricLine> mediaLyrics_;   // synced lines of the playing song, in start order
    QHash<QString,int> jellyfinAudioReopen_;
    int jellyfinAudioApplyTries_=0;
    void loadJellyfinHomePage(const QString& kind,const QString& title);
    bool autoplayNextEnabled() const;
    void chooseJellyfinAudio(int streamIndex);
    void applyRememberedJellyfinAudio();
    void openChapterList();
    void appendChapterRows();
    void chooseChapter(int index);
    QString choiceKey() const;
    jfplayer::Choice recallChoice() const;
    void rememberChoice(int audio,int subtitle);
    void noteAudioChoice(int ordinal);
    void noteSubtitleChoice(int index);
    static const QVector<QPair<int,QString>>& jellyfinQualities();
    QString jellyfinQualityText() const;
    void openJellyfinQualityList();
    void chooseJellyfinQuality(int index);
    qint64 jellyfinResumePending_=0;
    bool jellyfinApplyingResume_=false;
    bool jellyfinRestoring_=false;    // a remembered session's first page is loading
    bool signInRemember_=false;       // the sign-in page's opt-in row
    QString jellyfinSearchTerm_;      // the last accepted search term, prefilled into the keyboard
    QImage jellyfinBackdrop_;         // the open page's hero image (drawn by View, see pageBackdrop())
    QString jellyfinBackdropId_;
    QString jellyfinBackdropPage_;    // jellyfinPageKey() of the page that requested it
    // In-XMB sign-in page state (audit/JELLYFIN-NATIVE.md). The server comes from the registration; the user
    // name and password are typed on the XMB's own keyboard and stay in memory for this process only, and the
    // password is cleared when the page closes. signInError_ is the client's own message, shown on the page.
    QString signInServer_,signInUser_,signInPassword_,signInError_;
    void refreshJellyfinSignInPage();  // rebuild the page's rows in place, keeping the focused row
    void closeJellyfinSignInPage();    // pop it and forget the password
    void initJellyfin();
    void openJellyfin(const Entry& entry);
    void activateSeerr(const Entry& entry);
    void seerrField(const QString& field,const QString& value);
    void refreshSeerrPage();
    void refreshSeerrDownloads();
    void refreshSeerrSabStatus();
    void addSeerrDownloadOptions(const Entry& entry);
    void controlSeerrDownload(const Entry& entry,OptionCommand command);
    QVector<Entry> seerrDownloadRows() const;
    void resolveSeerrJellyfin(const QString& rowId,const QString& title,const QString& mediaType,const QString& tmdbId,bool is4k,const QVector<int>& seasons);
    void fetchSeerrTvSeason(const QString& rowId);
    void applySeerrJellyfinMatch(const QString& rowId,const JellyfinItem& item);
    void watchSeerrJellyfin(const QString& rowId);
    void loadSeerrPoster(const QString& rowId,const QString& path);
    void loadSeerrSearch(const QString& term,int page);
    void loadSeerrDetails(const QString& type,int id,const QString& title);
    void openSeerrRequests(int skip);
    void testSeerrConnection();
    void saveSeerrConfig();
    void submitSeerrRequest(const QString& type,int id,const QList<int>& seasons);
    void loadJellyfinPage(const QString& parent,const QString& title,int start=0,bool views=false,bool replace=false);
    void openJellyfinSearch(const QString& term);
    // ---- Music > Jellyfin Music (jellyfin_music_shell.cpp, audit/JELLYFIN-MUSIC.md) ----
    // One shared Jellyfin session: a Music entry opens the music pages when the TV row's session is live (or a remembered
    // one restores) and otherwise routes to the same sign-in page the TV row uses, then lands on the music pages.
    void refreshJellyfinMusicRow();
    void openJellyfinMusic(const Entry& entry);
    void startJellyfinMusicRoot();
    void openJellyfinMusicNode(const Entry& entry);
    void loadJellyfinMusicPage(const QString& kind,const QString& id,const QString& library,const QString& title,int start=0,bool replace=false);
    void openJellyfinMusicSearch(const QString& term);
    void buildJellyfinMusicPage(const JellyfinPage& result);
    QVector<Entry> jellyfinMusicRootRows(const QString& library);
    void rememberJellyfinTracks(const QVector<Entry>& rows);
    void showJellyfinTrack(const QString& itemId);
    bool applyJellyfinMusicArt(const QString& itemId,const QImage& image);
    static QString jellyfinRowDetail(const Entry& entry);
    static QString jellyfinMusicNodeDetail(const Entry& entry);
    bool jellyfinMusicWanted_=false;          // the sign-in page in front of the user was reached from the Music column
    int jellyfinMusicLibraries_=-1;           // music libraries the server listed last time, -1 until it has
    QString jellyfinMusicApp_,jellyfinMusicSearchLibrary_;
    struct JellyfinNowTrack { QString title, artist, album, albumId, albumTag; };
    QHash<QString,JellyfinNowTrack> jellyfinTracks_;   // item id -> what Now Playing shows for it (filled from the queue's rows)
    QHash<QString,QImage> jellyfinAlbumArt_;        // album id -> its picture, a few dozen, newest kept
    QStringList jellyfinAlbumArtOrder_;
    void loadJellyfinSearchPage(const QString& term,const QString& title,int start=0,bool replace=false);
    void openJellyfinMedia(const Entry& entry,bool fromBeginning=false);
    void playJellyfinQueue(const QVector<Entry>& rows,int selected,bool fromBeginning=false);
    // Play All / Shuffle Play on an album, artist or playlist row: the tracks are read window by window, then queued.
    void startJellyfinPlayAll(const Entry& node,bool shuffle);
    void continueJellyfinPlayAll(const JellyfinPage& result);
    static Entry jellyfinTrackEntry(const JellyfinItem& media,bool albumPage);
    struct JellyfinPlayAll { quint64 request=0; QString kind,id,library,title; bool shuffle=false; QVector<JellyfinItem> tracks; int fetched=0; };
    JellyfinPlayAll jellyfinPlayAll_;
    void startJellyfinMedia();
    void applyJellyfinResume();
    void reportJellyfinPlaybackState();
    void finishJellyfinPlayback(bool completed=false);
    void signOutJellyfin();
    // ---- Jellyfin setup page (jellyfin_setup_shell.cpp, audit/JELLYFIN-SETUP.md) ----
    // A page of the ordinary page model, like the sign-in page: nothing modal, nothing drawn here. The state is
    // in-memory only until Save writes the registration into apps.json (the --import-apps writer).
    jellyfinSetup::SetupState jfSetup_;
    jellyfinSetup::ServerProbe* jfProbe_=nullptr;
    jellyfinSetup::Discovery* jfDiscovery_=nullptr;
    bool jellyfinSetupOpen() const;
    void openJellyfinSetupPage(const QString& editId={});
    void refreshJellyfinSetupPage();
    void focusJellyfinSetupRow(const QString& id);
    void closeJellyfinSetupPage();
    void setJellyfinSetupAddress(const QString& typed);
    void checkJellyfinServer();
    void saveJellyfinSetup();
    void searchJellyfinServers();
    void activateJellyfinSetup(const Entry& entry);
    QVector<Entry> jellyfinSetupRows() const;
    DiscordClient discordFriends_;
    SteamOwned steamOwned_;
    OwnedGameList ownedGames_;      // purchased titles from the Steam Web API (may be empty without a key)
    SteamCollectionList baseCollections_; // Steam's raw user collections from cloud-storage-namespace-1.json
    QVector<SteamShortcut> steamShortcuts_; // the signed-in account's non-Steam shortcuts (steam_shortcuts.h); never part of ownedGames_
    SteamCollectionList collections_; // the account's own Steam library collections merged with steamOverlay_
    SteamUserOverlay steamOverlay_;   // local XMB favorites, custom collections and launch options
    QHash<QString,StoreItem> storeItemsById_; // last SteamStore response items by appId
    QString steamStoreSearchTerm_;
    QHash<QString,SteamDownload> watchedSteamDownloads_;
    QHash<QString,QString> steamLatestBuilds_; // installed app id -> public buildid in the client's appinfo (steam_account_state.h)
    bool watchedSteamDownloadsSeeded_=false;
    SteamInstallation steamInstalled_; // last local Steam scan, for the library folders
    SteamStore steamStore_;          // public storefront browser (browse + install handoff)
    QHash<int,QString> mediaTags_;   // per queue index, track tags read from the player
    QString mediaAlbum_;             // album of the loaded track, when tagged
    QString mediaArtist_,mediaTagTitle_; // artist / title tags of the loaded track (music page)
    QImage mediaCover_;              // embedded or folder cover of the loaded track (music page)
    void readMediaTags();            // fills the above from the player and the file's folder
    QString resumePath_;             // file whose playback may resume
    qint64 resumePending_=0;         // milliseconds to seek once the media reports Loaded
    QPointer<QProcess> game_;        // the launched title, kept so a return is observable
    // A web app adopted from a stale browser (P6/ZF6): the browser process an earlier run left on <data>/browser-profile.
    // It is not our QProcess, so it is watched through a process handle; it counts as the running title everywhere game_ does.
    quint32 adoptedPid_=0;
    void* adoptedHandle_=nullptr;
    QTimer adoptedWatch_;
    QElapsedTimer adoptedAge_;
    bool adoptedSeenWindow_=false;
    int adoptedNoWindow_=0;
    std::function<void(const QString&)> adoptedRestoreDisplay_;   // puts a title display mode back when the adopted browser ends
    bool adoptWebApp(const Entry& entry,const ContentApp& app,const QString& exe,const QString& window,const QString& profile,quint32 holderPid);
    bool trackAdopted(const QString& id,const QString& title,quint32 pid);
    void pollAdopted();
    void finishAdopted(const QString& why);
    QString gameTitle_;              // its title, for the return message
    QString gameCategory_;           // the column that launched the tracked content
    bool gameIsRpcs3_=false;         // the tracked process is RPCS3 (launched through the emulator path)
    QString steamGameId_;            // a Steam title handed to steam.exe, watched through the registry
    steamquit::Quitter steamQuitter_;   // closes a Steam title's own processes (Quit Game)
    QTimer steamWatch_;              // polls Steam's Running flags while steamGameId_ is set
    controller::PadSet controllerPads_;                        // one virtual pad per PlayStation controller while a title runs
    bool controllerReady_=false;                               // the backend factory and feed timer are set up
    QTimer controllerFeed_;                                    // feeds each controller to its own virtual pad
    QElapsedTimer steamWatchAge_;    // since the handoff (or last update tick), for the start timeout
    SteamTrackState steamTrack_;      // the pure lifecycle reducer's state (seenRunning/consecutiveStopped)
    bool ownedInFlight_=false;
    bool apiKeyAwaitOwned_=false;   // a Steam key was just saved: the next owned-list result is reported on the key page
    QString apiKeyResult_;          // that result, in words (never the key)
    QString steamRefreshNotice_;    // persona for the "Library refreshed for ..." notice
    // ---- What follows the signed-in Steam account (steam_account_shell.cpp; audit/STEAM-ACCOUNT-SWITCH.md lists it all) ----
    QString steamPersona_;          // persona name of steamId_ (loginusers.vdf); empty when unknown
    bool ownedFromKeyless_=false;   // ownedGames_ is this account's keyless local list, not Valve's owned list
    QTimer steamAccountPoll_;       // reads the registry's ActiveUser: a switch made inside the Steam client
    bool steamAccountPollStarted_=false;
    QString steamPollTriggered_;    // the account a poll-started refresh is already for
    void applySteamAccountSnapshot(SteamAccountSnapshot snapshot);   // the new account's data replaces the old, as one unit
    void resetSteamAccountState();        // drops every account-specific list, the in-flight owned request and stale pages
    void pollSteamActiveUser();
    void closeSteamLibraryPages();        // Steam folder/hub pages hold rows of the previous account
    QString steamLibrarySourceText() const;   // the keyless source sentence, empty when Valve's list is shown
    Entry steamAccountRow(const SteamAccount& account,bool anyActive) const;
    void refreshSteamAccountsPage();      // an open Steam Account page re-marks its rows after an external switch
    ActiveUserWatch steamAccountWatch_;   // fed by the sweep: Steam reported a different ActiveUser
    QString ownedSignature_;        // app ids + installed flags + collection ids, to skip unchanged rebuilds
    std::unique_ptr<SteamArtwork> steamArtwork_;
    std::unique_ptr<RawgArtwork> rawgArtwork_;
    QHash<QString,QString> rawgArtworkPaths_; // resolved cached RAWG art by row id; read without filesystem I/O while drawing
    std::unique_ptr<ImportedArt> importedArt_;   // key-free Steam store art for imported games (imported_art.h)
    QHash<QString,QString> importedArtPaths_;    // row id -> cached Steam header
    QHash<QString,QString> importedHeroPaths_;   // row id -> cached Steam library hero (backdrop)
    QSet<QString> fetchableApps_;                // imported game ids with no real manifest art (none, or the manager's generated card)
    QString artworkStatus_;
    QTimer steamRefresh_;
    QTimer downloadsRefresh_;        // re-reads Steam's queue while the Download Management page is the top page
    QElapsedTimer friendsAge_;
    QVector<DiscordFriend> discordFriendList_;
    QVector<Entry> staticFriendEntries_;
    QString discordFriendsError_;
    bool contentScanning_=false,contentLoaded_=false,contentRefreshPending_=false,friendsRefreshing_=false,showFriendsErrors_=false;
    void rebuildFriends();
    void refreshDiscordFriends(bool showErrors=false,bool force=false);
    void refreshOwnedGames();
    void steamLibraryAccountChanged(const QString& name);
    bool stageOwnedForRefresh() const;
    QString collectionLabel(const QString& appId) const;
    int steamVisibleTitleCount() const;                                // steamTitleCount() without Steam's own hidden games (R-L5)
    SteamHealth steamHealthNow() const;                                // R-D1: Steam's health, read from the registry and the process table
    SteamTitleView steamTitleView(const QString& appId) const;        // the one state of a Steam title (steam_title_state.h)
    QString steamTitleRowDetail(const QString& appId,const QString& label) const; // its row detail line
    bool startTracked(const QString& program,const QStringList& arguments,const QString& workingDirectory,const QString& title,const DisplaySpec& display={},
        std::function<bool(const std::function<void(const QString&)>&)> successor={});
    bool gameRunning() const;
    bool launchWebApp(const Entry& entry);   // true when the entry was handled here (Chromium window or an error page)
    bool inGame_=false;              // the XMB was raised over the running title (setInGame)
    QString quitTitle_;              // the title a Quit Game asked to close, for the closing message
    int quitStage_=0;                // 0 none, 1 WM_CLOSE posted, 2 terminate sent, 3 kill sent
    void syncInGameRows();
    void clearInGame();
    bool startSteamTracked(const QString& appId,const QString& title);
    bool startSteamNow(const QString& appId,const QString& title);
    bool launchSteamApp(const QString& appId,const QString& title);   // startSteamNow without the cover
    bool startSteamUriHandoff(const QString& appId,const QString& title);
    // Runs start() behind the launch cover (or at once when the cover is off or a title already runs).
    void coverLaunch(const QString& title,bool steam,std::function<bool()> start);
    // Open on a Steam title (launch_plan.h, audit/GAME-LAUNCH-OVERLAP.md): the launch command runs at once while the game-boot
    // animation plays (Overlap), or when it ends as before (XMB_LAUNCH_AFTER_BOOT_ANIM=1, no cover, no animation).
    void commitSteamLaunch(const Entry& entry);
    void launchTimelineMark(launchplan::Timeline::Event event);
    // The title window was first seen: give it the foreground and retry for a few seconds (launch_plan.h Activation).
    void gameActivationNotice(quint32 pid);
    void gameActivationTick();
    launchplan::Activation gameActivation_;
    QElapsedTimer gameActivationClock_;
    QTimer gameActivationTimer_;
    quint32 gameActivationPid_=0;
    launchplan::Timeline launchTimeline_;
    QElapsedTimer launchTimelineClock_;
    launchplan::Mode launchMode_=launchplan::Mode::AfterAnimation;
    LaunchCover* launchCover_=nullptr;
    std::function<QWidget*()> coverAnchor_;
    // ---- Steam background mode (steam_hidden.h, audit/STEAM-HIDDEN.md) ----
    bool steamHideActive(QString* why=nullptr) const;
    void ensureSteamClient(const QString& title,std::function<void()> then);
    void steamStartShow(const QString& text);
    void steamStartClear();
    void armSteamSweep(int milliseconds);
    void sweepSteamWindows();
    void steamReturnFocus();
    steamhide::ClientStarter steamStarter_;
    std::function<void()> steamStartWaiter_;   // what to do once the client is up (the launch that asked for it)
    QString steamStartTitle_;                  // page title for the start status; empty = status line only (kiosk start)
    QString steamStartText_;                   // the status page's text; the page is ours while message_ equals it
    QString steamStartStatus_;                 // the status line's text, to clear only our own
    bool steamLaunchPending_=false;            // a launch is waiting for the client; a second press is ignored
    bool steamBackgroundStartPending_=false;   // kiosk start asked for before the library scan found Steam
    QTimer steamSweep_;                        // hides stray Steam windows while armed
    QElapsedTimer steamSweepClock_;
    qint64 steamSweepUntil_=0;
    qint64 steamRaisedAt_=-100000;
    bool steamSignInRaised_=false;
    // ---- Steam launch stall (steam_stall.h, audit/STEAM-LAUNCH-STALL.md) ----
    void steamStallBegin(const QString& appId);
    void steamStallTick(bool registryRunning,bool updating);
    void steamStallEnd();
    void steamStallApply(const steamstall::Step& step,const QString& appId);
    QList<quint32> steamStallOwnerPids() const;
    quintptr xmbWindowHandle() const;
    steamstall::Machine steamStall_;
    QElapsedTimer steamStallClock_;
    steamstall::XmbState steamStallXmb_;
    bool steamStallXmbLowered_=false;
    QList<quint64> steamStallRaised_;          // Steam windows already brought forward in this launch
    QList<quint64> steamStallCandidates_;      // the windows to raise, from the last tick while stalled
    QStringList steamStallCandidateNames_;
    QList<quintptr> steamHiddenWindows_;       // windows the sweep hid since this launch began (a last resort when stalled)
    void pollSteamGame();
    void restoreFocus();
    int steamTitleCount() const;
    QVector<Entry> steamFolderEntries(const QString& mode) const;
    void openSteamFolder(const QString& mode);
    // Download Management (the firmware's seg_dlctrl row): the page's rows are Steam's own download
    // queue through scanSteamDownloads(), kept in the scanner's order and rebuilt in place by F5
    // (audit/STEAM-DOWNLOADS.md section 10).
    // `seerr` picks the page: false is the game queue (installer jobs, SteamCMD jobs and the Steam client's own
    // downloads), true is Seerr's media requests on a page of their own.
    QVector<Entry> steamDownloadRows(QString& error,bool seerr=false);
    void openSteamDownloads(bool seerr=false);
    // Asks the running Steam client to start or resume one title's download with its console command
    // `steam.exe +app_install <id>` (audit/STEAM-CLI.md), then re-reads the queue to say whether it moved.
    void startSteamClientDownload(const QString& appId,const QString& title,bool resume);
    // Sends a controller-first Steam console command (`+app_start_validation`, `+app_uninstall`, etc.)
    // to the running client without opening interactive confirmation dialogs or leaving Steam in front.
    void runSteamClientAction(const QString& consoleCommand,const QString& appId,const QString& title,
                              const QString& toastText,int refreshDelayMs=0);
    QHash<QString,QString> steamDownloadStates_;   // download page row app id -> SteamDownload::state
    void reloadSteamDownloads();
    void pollSteamDownloadsBackground();
    void openSteamStoreItemPage(const QString& appId,const QString& fallbackTitle,const QString& fallbackPrice);
    void applySteamOverlayAndRebuild();
    void sortGameEntries(int mode);
    std::shared_ptr<ReleaseGameQueue> releaseJobs_;
    // Returns true when the job was enqueued and Download Management opened; false when it was refused
    // (safe mode, invalid arguments, a duplicate, a full queue, or a save failure), after showing why.
    bool enqueueReleaseGame(const QString& title,const QString& releaseTitle,const QUrl& sourceUrl,
                            const QString& sourceSlug,const QString& gamesDirectory,const QVector<Download>& candidates={});
    void pumpReleaseJobs();
    void stopReleaseJobs();
    void restoreReleaseJobs();
    bool saveReleaseJobs() const;
    bool hasPausableReleaseJobs() const;
    // The configured game-library roots (the XMB_GAME_LIBRARY_ROOT override plus
    // every queued/restored release job's gamesDirectory). This is what the
    // routine pending-installer refresh scans for recovery manifests; it never
    // enumerates all drives, so a disconnected network drive cannot freeze XMB.
    QStringList configuredGameLibraryRoots() const;
    bool hasPausedReleaseJobs() const;
    void pauseAllReleaseJobs();
    void resumeAllReleaseJobs();
    QVector<Entry> releaseJobRows() const;
    void addReleaseDownloadOptions(const Entry& entry);
    void refreshReleaseJobRows();
    void activateReleaseJob(const Entry& entry);
    // Release-job cancellation and cleanup. releaseJobDetailId() names the job whose detail page is open
    // (empty otherwise); cancelReleaseJob() is the single source of the cancellation mutation (the detail
    // page's Cancel row and the Triangle menu's Cancel); forgetReleaseJob() drops a finalized job so it no
    // longer occupies a queue slot or lingers in Download Management.
    QString releaseJobDetailId() const;
    bool cancelReleaseJob(const QString& id);
    void forgetReleaseJob(const QString& id);
    quint64 scanRequest_=0,photoRequest_=0;
    bool loading_=false;
    // The settings-chain proceed stage holds the busy page (see busy()). Separate from loading_ so a scan
    // and a write can never clear each other's state.
    bool busy_=false;
    // The two values the busy page's determinate form reads (see busyProgress()/busySpinnerPhase()).
    // busyProgress_ is the 0..1 ratio an operation with a known total publishes; -1 (the default) is the
    // indeterminate wait page. busySpinnerPhase_ is the D8 ring's enable flag (>= 0 sweeps, computed from
    // busyClock_); -1 draws no ring. A file operation sets the ring while its total is unknown and flips
    // to busyProgress_ once the backend publishes a total.
    double busyProgress_=-1.;
    double busySpinnerPhase_=-1.;
    QElapsedTimer busyClock_;
    // The store's latest refusal, from Preferences::failed (the signal carries the reason for every case; the
    // store's error() only keeps the read/format ones). The write chain's failure page shows this text.
    QString lastPreferencesError_;
    QString status_;
    QTimer slideshow_,idle_;
    QString photoPath_;          // the file the photo viewer shows (openFile's photo branch)
    int slideshowIntervalMs_=0;  // the slideshow panel's speed for this session; 0: the Settings interval
    QStringList galleryPaths_;int galleryIndex_=0; // the Photo Gallery pile the viewer is stepping through
    QElapsedTimer activity_;
    qint64 idleTimeOverride_=-1;
    bool sessionHold_=false;         // the host display-awake request currently in effect
    QImage photo_;
    int photoRotation_=0;
    QVector<Category> categories_;
    QVector<int> selections_;
    int columnSink_=0;
    // `grouped` is a page the item menu's Group Content level rebuilt into letter folders: `groupedSource` keeps
    // the ungrouped rows so All can put them back without a rescan, and the folders' rows are the same entries.
    struct Page { QString title; QVector<Entry> entries; int selection=0; quint64 identity=0; QString trophyKey; QString directory; bool jellyfin=false,jellyfinViews=false,jellyfinSearch=false; QString jellyfinParent; QString jellyfinMusic,jellyfinLibrary; QString jellyfinHome; int jellyfinStart=0; bool downloads=false; bool seerrDownloads=false;QString steamCmd,seerr; bool continuePage=false; bool signIn=false; bool jfSetup=false; bool steamAccounts=false; bool grouped=false; QString groupKey; QVector<Entry> groupedSource; bool sysconfPlugin=false; QString playlistsType,playlistId; QString spotify,spotifyContext; QString dlna; int dlnaServer=-1; QString tailscale; QString wol,ha; bool weather=false; bool systemCheck=false; QString userInfo; int userInfoStep=0; bool browse=false; QString browsePath; QString browseFiles; bool libraryRoot=false; QVector<GameResult> downloadResults; bool gameDetails=false; RawgGameDetails gameDetailsData; int hydraRetryKind=0; QString hydraRetryUrl,hydraRetryName,hydraRetryQuery; quint64 hydraRequest=0; bool downloadHub=false; bool addGame=false; bool installer=false; QString apiKey; };
    QVector<Page> pages_;
    bool psMenu_=false;              // the PS-button system menu is showing
    bool desktopMode_=false;         // the XMB window is hidden for Desktop Mode (main.cpp DesktopMode)
    bool psConfirmOff_=false;      // its "Turn Off the System" confirmation step
    int psSelection_=0;
    // Item options panel state: the list itself, one parent level (Sort By), and the selection.
    bool optionsOpen_=false,optionsNested_=false;
    int optionsSelection_=0;
    QVector<MenuOption> options_,optionsParent_;
    QString optionsTitle_;
    void buildOptions();
    void openPlaylists(const QString& type);
    void openPlaylist(const QString& id);
    void refreshPlaylistPages();
    QVector<Entry> playlistsRows(const QString& type);
    QVector<Entry> playlistRows(const QString& id);
    void showPlaylistResult(PlaylistStore::Result result);
    QString playlistCountText(const QString& type,int count) const;
    // Item-menu rows and labels. Every title comes from explore_plugin_full's English table (A3); the row's
    // labelKey and condition travel with it so the panel log and the options dump can show what was built
    // and why (the same evidence path XMB_DUMP_ENTRIES already writes for the catalogue and folder pages).
    OptionLabel activateLabel(const Entry& entry) const;
    QString optionLabel(const OptionLabel& label);
    void addOption(const OptionLabel& label,OptionCommand command,const char* condition,bool enabled=true,
                   const QString& note={},int index=-1);
    qint64 optionResumePoint(const Entry& entry) const;   // 0 = no resume record for this row
    bool optionIsLocalContent(const Entry& entry) const;
    bool optionPageSortable() const;
    // Group Content: the list-level row the settled frame draws between Sort By and the item actions, and the
    // level it opens. `optionGroupable` is true on a page whose rows carry titles this build can group by first
    // letter (every ordinary list, never a provider or form page); `buildGroupContentMenu` is the level's own
    // row set; `groupPageBy` rebuilds the open page (GroupTitle / GroupAll).
    bool optionGroupable() const;
    void buildGroupContentMenu();
    void groupPageBy(OptionCommand command);
    void openGroupFolder(const Entry& entry);
    QString groupLetter(const QString& title);
    void logOptions(const Entry& entry);
    // The in-player variant of the same panel: Subtitles Off / one row per sidecar file, the audio
    // tracks the player reports, then Repeat and Shuffle (which used to hold the face buttons).
    bool playerPanel_=false;
    bool playFromBeginning_=false;   // one-shot: start the next local file at 0 instead of its stored position
    enum class PlayerPanelKind { Audio, Subtitle, Extras, Chapters };
    PlayerPanelKind playerPanelKind_=PlayerPanelKind::Extras;
    void notePlayerInfo(const char* icon,const QString& text);
    int playerInfoSerial_=0;QString playerInfoIcon_,playerInfoText_;
    void buildPlayerOptions();
    void refreshPlayerOptions();
    void dismissOptions();
    void resetOptions();
    QString entryKind(const Entry& entry) const;
    void showEntryInformation(const Entry& entry);
    void sortPageByDate(bool ascending,bool created);
    // The TV column's presence: the category is built like every other one and then stashed or restored here,
    // so hiding it is one erase (and the bar, the navigation indices and the entry dump all follow categories_).
    void syncTvColumn();
    Category tvCategory_;
    bool tvColumnStashed_=false;
    // The media columns, resolved from category_video/music/photo.xml on every start (the same mechanism as the
    // Network column). Declared here because they are built once from the firmware definition, not per frame.
    void resolveMediaColumns();
    // Subtitle and audio-track state. Discovery and parsing live in subtitles.cpp; this class owns the
    // choice, the cue lookup against the player's position and the session memory of that choice.
    bool subtitleLog_=false;
    QVector<subtitles::Track> subtitleTracks_;
    int subtitleTrackIndex_=-1;
    int subtitleCueNumber_=0;
    QString subtitleMediaPath_;          // the local file the tracks belong to
    QHash<QString,QString> subtitleChoice_; // media path -> sidecar path ("" = Off), this session only
    QVector<AudioTrackInfo> audioTracks_;
    QHash<int,QString> audioRejected_;   // track index -> why the backend would not switch to it
    int activeAudioTrack_=-1;
    void prepareSubtitles(const QString& path); // discover beside a file that is starting to play
    void applySubtitleTrack(int index);
    // Image tracks decode on a worker thread when chosen (subtitles::decodeImage); the result is matched
    // back by track path and by this generation, which every rebuild of subtitleTracks_ bumps, so a
    // decode that finishes after its film was closed is dropped.
    quint64 subtitleGeneration_=0;
    void startImageDecode(int index,const QByteArray& bytes={});
    void refreshAudioTracks();
    // Notification queue state. The front entry is the pop-up on screen; its lifetime starts when it is
    // promoted to the front, so a burst of events each gets its full 4 s in turn.
    QVector<Notification> notifications_;
    xmb::toast::MessageLog messageLog_;
    QTimer notificationTimer_;
    QElapsedTimer notificationClock_;
    bool notificationLog_=false;
    void promoteNotification();
    void expireNotifications();
    // The one place a message is raised or dismissed. The kind decides the surface View draws
    // (MessageKind); a Box also carries the action Cross accepts, so the confirm cue and the action are
    // the box's own (TRACED 0x00341870: snd_decide on the box's confirm button).
    void showMessage(const QString& text,MessageKind kind);
    void showMessage(const QString& title,const QString& body,MessageKind kind);
    void showConfirm(const QString& title,const QString& body,std::function<void()> accepted);
    void showErrorPage(const QString& title,const QString& cause,const QStringList& actions);
    void clearMessage();
    QString message_;
    MessageKind messageKind_=MessageKind::None;
    QStringList messageActions_;
    std::function<void()> messageAccept_;
    // The Box's answer row. messageBoxChoices_ is true only for a box raised by showConfirm, because only a
    // question has answers: a box raised by showMessage keeps the single-action path (Cross dismisses it) and
    // draws no live selection. messageBoxChoice_ is the answer, not the drawn slot - 0 = No (the console's
    // default and where every box starts), 1 = Yes - and boxChoiceSlot() maps it to the {Yes, No} draw order.
    bool messageBoxChoices_=false;
    BoxChoice messageBoxChoice_=BoxChoice::No;
    // XMB_DIALOG_LOG=1 names each box event (raised, moved, answered, cancelled) on stderr, so a scripted run
    // can prove the choice it made without reading pixels. Off by default, like the other per-surface logs.
    bool dialogLog_=false;
    QString mediaTitle_,renderer_;
    QDateTime clockOverride_;
    // Only the decoded pieces are kept (the .p3t itself is read again when the theme changes); nothing is written to disk.
    struct Theme { QString path,name,author,genre,version,comment,url; QImage background,notification; QVector<QImage> backgrounds; QByteArray sceneBytes; QHash<QString,QImage> icons; QHash<QString,P3t::Pointer> pointers;
    // The theme's appearance selections (P3t::fontSelection/colorSelection), mapped to the assets' font style index
    // (0 Rodin / 1 Seurat / 2 VAGRundschriftDLig) and the pinned month (1..12); -1 = the theme has no such element.
    int font=-1,color=-1; };
    Theme theme_;
    void loadTheme();
    bool mediaOpen_=false;
    PlaybackQueue mediaQueue_;
    quint64 mediaRequest_=0;
    int mediaFailures_=0;
    void startQueuedMedia();
    qint64 resumePositionFor(const QString& path) const;
    void storeResumePosition(const QString& path,qint64 positionMs,qint64 durationMs,const QString& title);
    void clearResumePosition(const QString& path);
    // ---- Continue Watching (audit/MEDIA-CONTROLS.md) ----
    // media/resume holds one JSON object, {id: {path, ms, dur, title, at}}, where id is the same
    // truncated SHA-1 of the path the earlier {id: milliseconds} map used. The old shape is still read
    // (and is what the migration finds on an upgraded data directory); a record with no path is a
    // legacy entry that has not been resolved yet and is never listed.
    void migrateResumePoints();                  // once, at load: resolve or drop pathless entries
    QVector<Entry> continueWatchingRows() const; // newest first, at most 20, nothing older than 30 days
    void openContinueWatching();
    void reloadContinueWatching();
    void removeContinueEntry(const QString& id,const QString& title);
    int rememberedResumeCount() const;
    void advanceMedia(bool failed,const QString& error={});
    void abandonFailedMedia();
    int category_=6;
    std::unique_ptr<QMediaPlayer> player_;
    std::unique_ptr<QAudioOutput> audio_;
    std::unique_ptr<QVideoSink> video_;
    std::unique_ptr<MusicTap> musicTap_;   // declared after player_ so it is destroyed first
    std::unique_ptr<QMediaPlayer> previewPlayer_;
    std::unique_ptr<QAudioOutput> previewAudio_;
    QTimer previewDebounce_;
    QString activePreviewPath_;
    void syncPreviewAudio();
    void stopPreviewAudio();
    void openDirectory(const QString& path,bool libraryRoot=false);
    void openFile(const Entry& entry);
    // Set by refreshDirectory() so the scan's result reports itself as a rescan of an already-open page
    // (the deterministic media event behind a "library updated" notification).
    bool directoryRefresh_=false;
    // The Display key's state (see mediaDisplayPinned()); cleared when playback ends.
    bool mediaDisplayPinned_=false;
    // ---- Steam accounts page state (Users > Steam Account) --------------------------------------------
    QVector<SteamAccount> steamAccounts_;
    std::shared_ptr<SteamCmdUi> steamCmd_;   // created on first use; its Secret members wipe themselves
    std::shared_ptr<SeerrUi> seerr_;
    SteamCmdUi& steamCmdState();
    QString steamAccountsError_;
    SteamSwitchPrompt steamSwitch_;
    SteamSwitchConfirmation steamSwitchConfirmation_;
    QString steamSwitchId_;
    bool steamSwitchHold_=false;      // XMB_STEAM_SWITCH_HOLD=1: log the handoff, start nothing (a test hook)
    bool steamPrompt_=false;          // one of the two prompt boxes is up
    void steamAccountSelected(const QString& steamId64);
    void steamSwitchNextStep();       // push the next Box of the two-step prompt
    void steamSwitchConfirmed();      // the model advanced one step: push step 2 or run the handoff
    void steamSwitchRun();
    void steamSwitchResult(bool ok,const QString& error);
    // The asynchronous switch (steam_switch.h): close Steam, select the account, start Steam, verify. Its
    // progress and result land on a status page while that page is up and as a notice once it was dismissed.
    SteamAccountSwitcher* steamSwitcher_=nullptr;
    QString steamStatusText_;         // the status page's text; the page is "ours" while message_ equals it
    void steamSwitchStatus(const QString& body);
    void steamSwitchFinished(const SteamSwitchResult& result);
    void steamSwitchCancel(const QString& why);
    void openSettings(const QString& page);
    void openChoices(const QString& key,const QString& title);
    // ---- The settings write chain ---------------------------------------------------------------------
    // One write in flight. The Ask stage is a Box (its accepted callback is this object's own, so the two
    // answers are the two branches of Shell::activate's Box path); the Proceed stage raises the busy page;
    // the Finish stage is a Page message that names the new value or the write's real error.
    enum class WriteStage { None, Ask, Proceed, FinishOk, FinishFailed };
    struct SettingsWrite {
        WriteStage stage=WriteStage::None;
        QString key,label,valueText,result;
        QVariant value;
        QString askBody,proceedText,okText,failText;
        bool slow=false;      // the write gets the Proceed stage
        bool popBand=false;   // a band was open: the finish returns to the row list
        bool host=false;      // the write goes to the computer, not the app's store
        bool asyncAutostart=false; // Start at Sign-in: runs PowerShell + schtasks read-back off the GUI thread
        bool resetAll=false;  // Restore Default Settings: one atomic multi-key write
        bool themeToSystem=false; // "Original" over a wallpaper: clears the theme AND the background mode
    };
    SettingsWrite settingsWrite_;
    quint64 settingsWriteToken_=0;
    void beginSettingWrite(const Entry& entry);
    void beginResetWrite();           // Restore Default Settings: the console's own top|proceed|finish chain
    void startSettingsWritePage();    // Ask accepted (or skipped): Proceed, then runSettingWrite()
    void runSettingWrite();           // the write itself, then the Finish stage
    void completeSettingWrite(bool ok,const QString& error);
    // Restart / Sleep after the confirm: hold the busy page, run act() once the page has had a frame, then
    // release it (Sleep returns only after resume; Restart returns while Windows closes programs).
    void runPowerAction(const QString& busyText,const QString& failTitle,bool returnsAfterEffect,std::function<bool(QString*)> act);
    bool powerHeld_=false;
    QString powerMessage_;
    quint64 powerHoldToken_=0;
    void finishSettingWrite();        // the Finish page was dismissed: back to the row list
    void cancelSettingWrite(const QString& why);
    // Restore Default Settings: every key this build stores, set back to the default Preferences documents
    // (preferences.cpp defaultValue). Called only from the confirmed box, and logged with the count.
    void restoreDefaultSettings();
    void applyPreferences();
    void touch();
    void stepPhoto(int delta);
    void showPhoto();
    void rebuildUsers();
    // P3 Log Out / Automatic Login. loggedOut_ is the session state only (never stored): a restart applies
    // Profiles::startsSignedIn() again. loginCategories_ is the one-column set categories() returns meanwhile.
    bool loggedOut_=false;
    QVector<Category> loginCategories_;
    void logOut();
    // Ends everything the signed-in user had open (playback, pages, panels, messages). Shared by a user switch
    // and Log Out: the console reloads the XMB in both cases.
    void endUserSurfaces();
    // P4 avatar editing: the user's Information page (step 1), the icon page (2), the Pictures page (3).
    void openUserInfo(const QString& id);
    void openUserIcons(const QString& id);
    void openUserIconFiles(const QString& id);
    void chooseUserIcon(QString id,QString icon,QString picture={}); // copies: it pops the page the row lives on
    void refreshUserInfoPages();
    QImage userIconImage(const Profile& profile) const;
    void addInstalledApps();
    void openTrophyCollection();
    void openTrophySet(const QString& setKey);
    void openGameDataUtility();
    void openHddPage(const QString& title,std::function<QVector<Entry>(QString*)> build,
                     const QString& emptyTitle,const QString& emptyText);
    void probeHddContent();
    // PS3 saved data (save_data.cpp rows): where Copy writes, why Delete would be refused (empty = allowed), and the
    // in-place rebuild of an open saved-data page after a copy or delete lands.
    QString saveBackupDir() const;
    QString saveDeleteRefusal(const Entry& entry);
    void reloadSaveDataPage();
    bool hddHasTrophies_=false,hddHasGameData_=false;
    quint64 hddProbeRequest_=0;
    // Steam achievements as trophies (steam_trophy_shell.cpp): the source handed to the Trophy Collection workers, the
    // keyless rarity/icon fetcher, the in-place refresh of an open trophy page when its data lands, and the unlock poll
    // that raises the trophy notification for an achievement earned while the XMB runs.
    SteamTrophySource steamTrophySource() const;
    void initSteamTrophies();
    void pollSteamTrophies();
    void refreshTrophyPage(const QString& appId);
    void requestSteamTrophyArt(const QString& appId);
    std::unique_ptr<SteamAchievementFetch> trophyFetch_;
    QTimer steamTrophyPoll_;
    QHash<QString,qint64> steamTrophyMtimes_;
    QHash<QString,QSet<QString>> steamTrophyUnlocked_;
    QString steamTrophyBaselineAccount_;
    bool steamTrophyPolling_=false;
    QTimer steamTrophyRefresh_;            // coalesces rarity/icon arrivals into one page rebuild
    QSet<QString> steamTrophyRefreshApps_;
    bool steamTrophyRefreshing_=false;
    void rebuildTrophyPage();
    // Builds the Network column's rows from the firmware's own category_network.xml (audit/XMBML-NETWORK.md),
    // keeping the built-in rows when the definition cannot be read.
    void resolveNetworkColumn();
    // RPCS3 next to dev_hdd0 (the emulator whose dev_flash/dev_hdd0 we read), or empty.
    QString emulatorPath() const;
    void launch(const Entry& entry);
    int& currentSelection() { return pages_.isEmpty()?selections_[category_]:pages_.last().selection; }
};
}

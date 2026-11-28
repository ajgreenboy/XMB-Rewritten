#pragma once

// The Steam title state model (audit/STEAM-WORKFLOW-SPEC-2026-11-27.md section 3, R-S1..R-S3): every Steam title has
// exactly one state at a time, and every surface (row detail line, Triangle options, info page, toast) reads it from
// here instead of re-deriving it from several fields and pollers. Pure: no Steam files, no registry, no GUI. The shell
// gathers the facts (manifest, queue, launch tracking, appinfo) and hands them to steamTitleState().
//
// "Update available" (R-S2) comes from two local sources, no network call:
//   - the installed manifest's StateFlags "Update Required" / "Update Optional" bits, which Steam sets itself, and
//   - the installed manifest's buildid against the public buildid in the client's cached appcache/appinfo.vdf
//     (steam_appinfo.h), valid as of the last time the client refreshed its app info. That comparison is made only
//     for a title on the public branch and only when the cached build is NEWER than the installed one, so a stale
//     cache or a beta branch can never invent an update.

#include <QString>
#include <QtGlobal>

namespace xmb {

enum class SteamTitleState {
    NotOwned,         // a store item the account does not own
    NotInstalled,     // owned, no complete manifest
    Queued,           // in Steam's download queue, not started (or paused), not installed
    Installing,       // downloading / staging a title that is not installed yet
    UpdateAvailable,  // installed, and Steam or the cached app info says a newer build exists
    Updating,         // installed, and its update is running or queued in Steam
    Installed,
    Launching,        // the XMB asked Steam to start it and Steam has not reported it running yet
    Running,
    Stopping,         // the quit stages are in progress
    Unavailable       // something specific stops it; see SteamUnavailableReason
};

// What Cross does on the title (R-S1 table). The shell maps these to its own Actions.
enum class SteamTitlePrimary {
    None,             // ignore the press (Launching, Stopping)
    OpenStorePage,
    Install,
    OpenDownloads,
    Update,
    Launch,
    ReturnToGame,
    ShowReason
};

// R-S3: an unavailable title always names its reason.
enum class SteamUnavailableReason {
    None,
    SteamMissing,      // steam.exe was not found
    SignedOut,         // Steam is up but nobody is signed in
    Offline,           // Steam is in offline mode and the action needs the network
    DiskSpace,         // not enough room on `driveName`
    NotConfirmed,      // Steam did not confirm the title started
    AccountMismatch,   // Steam is signed in as another account than the library on screen (R-A4)
    ManifestError      // the manifest could not be read as a complete install
};

enum class SteamQueueState { None, Queued, Active, Paused };

struct SteamTitleFacts {
    bool owned = false;        // in the account's owned list (an installed title counts as owned)
    bool installed = false;    // a complete manifest exists (StateFlags bit 4)
    qulonglong stateFlags = 0; // the manifest's StateFlags; 0 when not installed or unreadable
    QString installedBuildId;
    QString betaKey;           // the installed manifest's beta branch; empty or "public" means the public branch
    QString latestBuildId;     // appinfo's public buildid; empty when unknown
    SteamQueueState queue = SteamQueueState::None;
    double queueFraction = -1.0; // progress of the queued/active phase in [0, 1]; negative = Steam published no counters
    bool launching = false;    // launch handed to Steam, not yet confirmed running
    bool running = false;      // Steam reports the title running
    bool stopping = false;     // quit stages in progress
    SteamUnavailableReason unavailable = SteamUnavailableReason::None;
    QString driveName;         // the drive an out-of-space reason names
};

struct SteamTitleView {
    SteamTitleState state = SteamTitleState::NotInstalled;
    SteamTitlePrimary primary = SteamTitlePrimary::None;
    SteamUnavailableReason reason = SteamUnavailableReason::None; // set only for Unavailable
    // The row's detail text for the state, in the user's words. Empty for Installed (the row shows only its
    // collection label) and for NotOwned (the store page shows the price).
    QString detail;
};

// True when `latestBuildId` is a newer public build than the installed one and the install follows the public branch.
// Both ids must be plain digits; anything else (empty, a beta key, a non-numeric id, an older cached build) is false.
bool steamBuildIsOutdated(const QString& installedBuildId, const QString& betaKey, const QString& latestBuildId);

// True when the installed manifest or the build comparison says an update is available.
bool steamUpdateAvailable(const SteamTitleFacts& facts);

// The reducer. Precedence, first match wins: Stopping, Running, Launching, Unavailable (explicit reason), the queue
// (Updating when installed, Installing when not, Queued while waiting or paused and not installed), UpdateAvailable,
// Installed, NotInstalled (owned), NotOwned.
SteamTitleView steamTitleState(const SteamTitleFacts& facts);

// R-S3 sentence for a reason ("Needs Steam to be signed in", ...).
QString steamUnavailableText(SteamUnavailableReason reason, const QString& driveName = {});

// The detail line a row shows for `view`. `collectionLabel` is the title's collection label (may be empty). Installed
// shows the label alone; NotInstalled and UpdateAvailable append their state after it ("Label - Not installed");
// every other state replaces the label with its own text.
QString steamTitleRowDetail(const SteamTitleView& view, const QString& collectionLabel);

} // namespace xmb

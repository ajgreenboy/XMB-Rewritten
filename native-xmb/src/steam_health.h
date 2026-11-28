#pragma once

// Steam's health as the Game column can state it (audit/STEAM-WORKFLOW-SPEC-2026-11-27.md R-D1, R-D2) and the
// account-mismatch launch guard (R-A4). Pure: the shell reads the registry and the process table (steam_hidden.h's
// readClientState) and hands the facts over; nothing here touches Steam, the registry or the GUI.

#include <QString>
#include <QtGlobal>

namespace xmb {

enum class SteamHealthState {
    NotInstalled,         // no steam.exe where the XMB looks for Steam
    InstalledNotRunning,  // steam.exe exists, no client process is registered
    Starting,             // the XMB started the client and it has not registered yet
    RunningSignedOut,     // the client runs and nobody is signed in (its sign-in window is up)
    RunningSignedIn,      // the client runs and an account is signed in
    OfflineMode           // signed in, and the client is known to be in offline mode
};

// Offline mode has no verified read-only source yet (the spec lists it as a state; the real signal is a spike item), so
// the shell passes Unknown and the model never claims "offline" it was not told about.
enum class SteamOfflineKnowledge { Unknown, Online, Offline };

struct SteamHealthFacts {
    bool exeFound = false;           // <steam root>/steam.exe is a file
    bool clientAlive = false;        // a live steam.exe process is registered under ActiveProcess\pid
    bool startInProgress = false;    // the XMB's own client start (steamhide::ClientStarter) is running
    qulonglong activeUser = 0;       // ActiveProcess\ActiveUser: the 32-bit account id, 0 = nobody signed in
    SteamOfflineKnowledge offline = SteamOfflineKnowledge::Unknown;
};

struct SteamHealth {
    SteamHealthState state = SteamHealthState::NotInstalled;
    qulonglong activeUser = 0;       // set only for RunningSignedIn and OfflineMode
};

SteamHealth steamHealth(const SteamHealthFacts& facts);

// The one line the Steam hub states. `persona` is the signed-in account's persona name from loginusers.vdf; when it is
// empty the line says "signed in" rather than inventing a name.
QString steamHealthText(const SteamHealth& health, const QString& persona = {});

// R-D2: why "Steam could not be started" happened, in words. `exeFound` false means steam.exe is missing; otherwise
// Windows refused to start it. The signed-out and offline cases come from the health state when Steam did start.
QString steamStartFailureText(bool exeFound, const SteamHealth& health);

// R-A4: the signed-in account (what Steam reports) against the account whose library is on screen. Only an observed
// difference between two known ids blocks a launch; an unknown id on either side never does, because the XMB must not
// refuse a launch it cannot prove is wrong (a client that is not running reports no account at all).
enum class SteamAccountGuard { Ok, DifferentAccount };
SteamAccountGuard steamAccountGuard(const QString& libraryAccountId, const QString& signedInAccountId);

// The message a blocked launch shows.
QString steamAccountGuardText();

} // namespace xmb

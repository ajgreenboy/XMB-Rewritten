#include "steam_health.h"

#include <QCoreApplication>

namespace xmb {
namespace {
QString tr(const char* text) {
    return QCoreApplication::translate("SteamHealth", text);
}
} // namespace

SteamHealth steamHealth(const SteamHealthFacts& facts) {
    SteamHealth health;
    if (!facts.exeFound) {
        health.state = SteamHealthState::NotInstalled;
        return health;
    }
    if (facts.clientAlive) {
        if (facts.activeUser == 0) {
            health.state = SteamHealthState::RunningSignedOut;
            return health;
        }
        health.activeUser = facts.activeUser;
        health.state = facts.offline == SteamOfflineKnowledge::Offline ? SteamHealthState::OfflineMode
                                                                       : SteamHealthState::RunningSignedIn;
        return health;
    }
    health.state = facts.startInProgress ? SteamHealthState::Starting : SteamHealthState::InstalledNotRunning;
    return health;
}

QString steamHealthText(const SteamHealth& health, const QString& persona) {
    const QString name = persona.trimmed();
    switch (health.state) {
    case SteamHealthState::NotInstalled: return tr("Steam is not installed");
    case SteamHealthState::InstalledNotRunning: return tr("Steam is not running");
    case SteamHealthState::Starting: return tr("Starting Steam...");
    case SteamHealthState::RunningSignedOut: return tr("Steam is running, nobody is signed in");
    case SteamHealthState::RunningSignedIn:
        return name.isEmpty() ? tr("Steam is running, signed in") : tr("Steam is running, signed in as %1").arg(name);
    case SteamHealthState::OfflineMode:
        return name.isEmpty() ? tr("Steam is in offline mode") : tr("Steam is in offline mode, signed in as %1").arg(name);
    }
    return {};
}

QString steamStartFailureText(bool exeFound, const SteamHealth& health) {
    if (!exeFound) return tr("Steam could not be started: steam.exe was not found. Check the Steam installation.");
    switch (health.state) {
    case SteamHealthState::RunningSignedOut:
        return tr("Steam is running but nobody is signed in. Sign in to Steam, then try again.");
    case SteamHealthState::OfflineMode:
        return tr("Steam is in offline mode and could not start this title. Go online in Steam, then try again.");
    default: break;
    }
    return tr("Steam could not be started: Windows refused to run steam.exe. Check that Steam starts on its own.");
}

SteamAccountGuard steamAccountGuard(const QString& libraryAccountId, const QString& signedInAccountId) {
    const QString library = libraryAccountId.trimmed();
    const QString signedIn = signedInAccountId.trimmed();
    if (library.isEmpty() || signedIn.isEmpty()) return SteamAccountGuard::Ok;
    return library == signedIn ? SteamAccountGuard::Ok : SteamAccountGuard::DifferentAccount;
}

QString steamAccountGuardText() {
    return tr("Steam is signed in as a different account than this library. Wait for the library to follow, or sign in to the right account in Steam.");
}

} // namespace xmb

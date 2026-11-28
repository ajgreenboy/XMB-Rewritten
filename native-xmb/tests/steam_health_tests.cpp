// Tests for steam_health.h: the Steam health model (R-D1) with one case per state and the precedence between them, the
// hub line it produces, the start-failure wording (R-D2), and the account-mismatch launch guard (R-A4). Pure inputs only;
// the shell's registry and process reads are not exercised here (they need a real client).

#include "steam_health.h"
#include "steam_refresh.h"

#include <QCoreApplication>
#include <cstdio>

using namespace xmb;

namespace {

int failures = 0;
int checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
void checkText(const QString& got, const QString& want, const char* what) {
    ++checks;
    if (got != want) {
        std::fprintf(stderr, "FAIL: %s\n  want: %s\n  got:  %s\n", what, qPrintable(want), qPrintable(got));
        ++failures;
    }
}

SteamHealthFacts facts(bool exe, bool alive, bool starting, qulonglong user, SteamOfflineKnowledge offline = SteamOfflineKnowledge::Unknown) {
    SteamHealthFacts f;
    f.exeFound = exe;
    f.clientAlive = alive;
    f.startInProgress = starting;
    f.activeUser = user;
    f.offline = offline;
    return f;
}

void healthTests() {
    check(steamHealth(facts(false, false, false, 0)).state == SteamHealthState::NotInstalled, "no steam.exe: NotInstalled");
    check(steamHealth(facts(false, true, true, 5)).state == SteamHealthState::NotInstalled, "no steam.exe wins over any stale registry state");
    check(steamHealth(facts(true, false, false, 0)).state == SteamHealthState::InstalledNotRunning, "exe, no client: InstalledNotRunning");
    check(steamHealth(facts(true, false, false, 7)).state == SteamHealthState::InstalledNotRunning, "a leftover ActiveUser without a live client is not 'signed in'");
    check(steamHealth(facts(true, false, true, 0)).state == SteamHealthState::Starting, "our start in progress, client not registered: Starting");
    check(steamHealth(facts(true, true, true, 0)).state == SteamHealthState::RunningSignedOut, "client up, nobody signed in, even while our start still waits: RunningSignedOut");
    check(steamHealth(facts(true, true, false, 0)).state == SteamHealthState::RunningSignedOut, "client up, ActiveUser 0: RunningSignedOut");
    {
        const auto h = steamHealth(facts(true, true, false, 39734273));
        check(h.state == SteamHealthState::RunningSignedIn && h.activeUser == 39734273, "client up, signed in: RunningSignedIn(account)");
    }
    check(steamHealth(facts(true, true, false, 5, SteamOfflineKnowledge::Online)).state == SteamHealthState::RunningSignedIn, "known online: RunningSignedIn");
    check(steamHealth(facts(true, true, false, 5, SteamOfflineKnowledge::Unknown)).state == SteamHealthState::RunningSignedIn, "unknown offline state is never reported as offline");
    {
        const auto h = steamHealth(facts(true, true, false, 5, SteamOfflineKnowledge::Offline));
        check(h.state == SteamHealthState::OfflineMode && h.activeUser == 5, "told offline while signed in: OfflineMode");
    }
    check(steamHealth(facts(true, true, false, 0, SteamOfflineKnowledge::Offline)).state == SteamHealthState::RunningSignedOut, "offline with nobody signed in is still signed out");
    check(steamHealth(facts(true, false, false, 0, SteamOfflineKnowledge::Offline)).state == SteamHealthState::InstalledNotRunning, "offline knowledge without a client means nothing");
}

void textTests() {
    checkText(steamHealthText({SteamHealthState::NotInstalled, 0}), "Steam is not installed", "text: not installed");
    checkText(steamHealthText({SteamHealthState::InstalledNotRunning, 0}), "Steam is not running", "text: not running");
    checkText(steamHealthText({SteamHealthState::Starting, 0}), "Starting Steam...", "text: starting");
    checkText(steamHealthText({SteamHealthState::RunningSignedOut, 0}), "Steam is running, nobody is signed in", "text: signed out");
    checkText(steamHealthText({SteamHealthState::RunningSignedIn, 5}, "Fixture Persona"), "Steam is running, signed in as Fixture Persona", "text: signed in names the account");
    checkText(steamHealthText({SteamHealthState::RunningSignedIn, 5}, "  "), "Steam is running, signed in", "text: signed in with no persona invents no name");
    checkText(steamHealthText({SteamHealthState::OfflineMode, 5}, "Fixture Persona"), "Steam is in offline mode, signed in as Fixture Persona", "text: offline names the account");
    checkText(steamHealthText({SteamHealthState::OfflineMode, 5}), "Steam is in offline mode", "text: offline, no persona");
}

void failureTextTests() {
    const SteamHealth none{SteamHealthState::InstalledNotRunning, 0};
    check(steamStartFailureText(false, none).contains("steam.exe was not found"), "start failure: no steam.exe is named as such");
    check(steamStartFailureText(true, none).contains("refused to run steam.exe"), "start failure: a refused start is named as such");
    check(steamStartFailureText(true, {SteamHealthState::RunningSignedOut, 0}).contains("nobody is signed in"), "start failure: signed out is named as such");
    check(steamStartFailureText(true, {SteamHealthState::OfflineMode, 5}).contains("offline mode"), "start failure: offline is named as such");
    const QString a = steamStartFailureText(false, none), b = steamStartFailureText(true, none);
    const QString c = steamStartFailureText(true, {SteamHealthState::RunningSignedOut, 0}), d = steamStartFailureText(true, {SteamHealthState::OfflineMode, 5});
    check(a != b && a != c && a != d && b != c && b != d && c != d, "start failure: the four causes read differently");
}

void guardTests() {
    const QString a = "76561198000000001", b = "76561198000000002";
    check(steamAccountGuard(a, a) == SteamAccountGuard::Ok, "guard: same account launches");
    check(steamAccountGuard(a, b) == SteamAccountGuard::DifferentAccount, "guard: a different signed-in account blocks the launch");
    check(steamAccountGuard(a, "") == SteamAccountGuard::Ok, "guard: Steam reports nobody (not running): no block");
    check(steamAccountGuard("", b) == SteamAccountGuard::Ok, "guard: no library account on screen: no block");
    check(steamAccountGuard("", "") == SteamAccountGuard::Ok, "guard: nothing known: no block");
    check(steamAccountGuard(" " + a + " ", a) == SteamAccountGuard::Ok, "guard: ids are trimmed");
    check(steamAccountGuardText().contains("different account"), "guard: the message says why");
    // The id the guard compares is the SteamID64 the shell reads from ActiveUser (steam_refresh.h's conversion).
    check(steamIdFromActiveUser(39734273) == a && steamAccountGuard(a, steamIdFromActiveUser(39734274)) == SteamAccountGuard::DifferentAccount,
          "guard: ActiveUser ids convert to the SteamID64 the library uses before they are compared");
    check(steamAccountGuard(a, steamIdFromActiveUser(0)) == SteamAccountGuard::Ok, "guard: ActiveUser 0 (nobody) never blocks");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    healthTests();
    textTests();
    failureTextTests();
    guardTests();
    std::printf("steam health tests: %d check(s), %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}

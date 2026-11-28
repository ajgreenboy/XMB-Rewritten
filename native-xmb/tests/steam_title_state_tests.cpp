// Tests for steam_title_state.h, the Steam title state model (audit/STEAM-WORKFLOW-SPEC-2026-11-27.md section 3):
//   - the reducer's precedence over every state in the spec's table (R-S1),
//   - "Update available" from the manifest's StateFlags bits and from the installed buildid against the public
//     buildid in appinfo, including every way that comparison must stay silent (R-S2),
//   - the named reasons for Unavailable (R-S3),
//   - the row detail text each state produces, which the shell shows verbatim,
//   - the manifest fields the scan now carries (StateFlags, BetaKey) over a synthetic Steam root.
// All fixtures are fake ids and "Fixture ..." titles built here; no real Steam data is read. The scratch directory is
// the first argument (QTemporaryDir is avoided: it fails on some machines for an environmental reason).

#include "steam_library.h"
#include "steam_title_state.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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

QString scratchRoot;

bool writeFile(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return file.write(bytes) == bytes.size();
}

SteamTitleFacts installed() {
    SteamTitleFacts facts;
    facts.owned = true;
    facts.installed = true;
    facts.stateFlags = 4;
    facts.installedBuildId = "1000";
    return facts;
}

void stateTableTests() {
    {
        const auto view = steamTitleState({});
        check(view.state == SteamTitleState::NotOwned && view.primary == SteamTitlePrimary::OpenStorePage && view.detail.isEmpty(),
              "not owned: store item, Cross opens the store page, no row text of its own");
    }
    {
        SteamTitleFacts f;
        f.owned = true;
        const auto view = steamTitleState(f);
        check(view.state == SteamTitleState::NotInstalled && view.primary == SteamTitlePrimary::Install, "owned, not installed: Install");
        checkText(view.detail, "Not installed", "owned, not installed: row text");
    }
    {
        const auto view = steamTitleState(installed());
        check(view.state == SteamTitleState::Installed && view.primary == SteamTitlePrimary::Launch && view.detail.isEmpty(),
              "installed: Launch, no row text (the row shows only its collection label)");
    }
    {
        SteamTitleFacts f;
        f.owned = true;
        f.queue = SteamQueueState::Queued;
        auto view = steamTitleState(f);
        check(view.state == SteamTitleState::Queued && view.primary == SteamTitlePrimary::OpenDownloads, "queued, not installed: open Download Management");
        checkText(view.detail, "Queued", "queued: row text");
        f.queue = SteamQueueState::Paused;
        view = steamTitleState(f);
        check(view.state == SteamTitleState::Queued, "a paused first install is still waiting in the queue");
        checkText(view.detail, "Paused", "paused install: row text");
    }
    {
        SteamTitleFacts f;
        f.owned = true;
        f.queue = SteamQueueState::Active;
        f.queueFraction = 0.434;
        auto view = steamTitleState(f);
        check(view.state == SteamTitleState::Installing && view.primary == SteamTitlePrimary::OpenDownloads, "active download, not installed: Installing");
        checkText(view.detail, "Installing 43%", "installing: percent from the queue's own counters");
        f.queueFraction = -1.0;
        checkText(steamTitleState(f).detail, "Installing", "installing with no counters: no invented percent");
        f.queueFraction = 7.0;
        checkText(steamTitleState(f).detail.right(4), "100%", "a fraction above 1 is clamped, never shown as 700%");
    }
    {
        auto f = installed();
        f.queue = SteamQueueState::Active;
        f.queueFraction = 0.5;
        auto view = steamTitleState(f);
        check(view.state == SteamTitleState::Updating && view.primary == SteamTitlePrimary::OpenDownloads, "active download of an installed title: Updating");
        checkText(view.detail, "Updating 50%", "updating: row text");
        f.queue = SteamQueueState::Queued;
        view = steamTitleState(f);
        check(view.state == SteamTitleState::Updating, "a queued update of an installed title is Updating, not Queued");
        checkText(view.detail, "Update queued", "queued update: row text");
        f.queue = SteamQueueState::Paused;
        checkText(steamTitleState(f).detail, "Update paused", "paused update: row text");
    }
    {
        auto f = installed();
        f.launching = true;
        auto view = steamTitleState(f);
        check(view.state == SteamTitleState::Launching && view.primary == SteamTitlePrimary::None, "launching: a second press is ignored");
        checkText(view.detail, "Starting...", "launching: row text");
        f.running = true;
        view = steamTitleState(f);
        check(view.state == SteamTitleState::Running && view.primary == SteamTitlePrimary::ReturnToGame, "running wins over launching: return to game");
        checkText(view.detail, "Running", "running: row text");
        f.stopping = true;
        view = steamTitleState(f);
        check(view.state == SteamTitleState::Stopping && view.primary == SteamTitlePrimary::None, "stopping wins over running; a press is ignored");
        checkText(view.detail, "Closing...", "stopping: row text");
    }
}

void precedenceTests() {
    auto f = installed();
    f.stateFlags = 6;   // update required
    f.queue = SteamQueueState::Active;
    check(steamTitleState(f).state == SteamTitleState::Updating, "a running update outranks 'update available'");
    f.queue = SteamQueueState::None;
    f.unavailable = SteamUnavailableReason::SignedOut;
    check(steamTitleState(f).state == SteamTitleState::Unavailable, "an explicit unavailable reason outranks 'update available'");
    f.running = true;
    check(steamTitleState(f).state == SteamTitleState::Running, "a running title stays Running whatever else is flagged");
    SteamTitleFacts o;
    o.owned = true;
    o.unavailable = SteamUnavailableReason::DiskSpace;
    o.queue = SteamQueueState::Active;
    check(steamTitleState(o).state == SteamTitleState::Unavailable, "unavailable outranks the queue");
}

void updateTests() {
    auto f = installed();
    f.stateFlags = 6;
    auto view = steamTitleState(f);
    check(view.state == SteamTitleState::UpdateAvailable && view.primary == SteamTitlePrimary::Update, "StateFlags bit 2 (Update Required): Update available");
    checkText(view.detail, "Update required", "update available: row text");
    f.stateFlags = 4 | 16;
    check(steamTitleState(f).state == SteamTitleState::UpdateAvailable, "StateFlags bit 16 (Update Optional): Update available");
    f.stateFlags = 4;
    check(steamTitleState(f).state == SteamTitleState::Installed, "StateFlags 4 alone: Installed");
    f.stateFlags = 4 | 8192;
    check(steamTitleState(f).state == SteamTitleState::Installed, "the App Running bit is not an update");

    // Build comparison.
    f.stateFlags = 4;
    f.installedBuildId = "1000";
    f.latestBuildId = "1001";
    check(steamTitleState(f).state == SteamTitleState::UpdateAvailable, "a newer public build in appinfo: Update available");
    f.latestBuildId = "1000";
    check(steamTitleState(f).state == SteamTitleState::Installed, "the same build: Installed");
    f.latestBuildId = "999";
    check(steamTitleState(f).state == SteamTitleState::Installed, "a stale cached build older than the installed one never invents an update");
    f.latestBuildId.clear();
    check(steamTitleState(f).state == SteamTitleState::Installed, "no appinfo build: Installed (unknown stays unknown)");
    f.latestBuildId = "1001";
    f.installedBuildId.clear();
    check(steamTitleState(f).state == SteamTitleState::Installed, "no installed build id: no comparison");
    f.installedBuildId = "1000";
    f.betaKey = "beta";
    check(steamTitleState(f).state == SteamTitleState::Installed, "a title on a beta branch is never compared with the public build");
    f.betaKey = "public";
    check(steamTitleState(f).state == SteamTitleState::UpdateAvailable, "BetaKey public means the public branch");
    f.betaKey = " PUBLIC ";
    check(steamTitleState(f).state == SteamTitleState::UpdateAvailable, "BetaKey is trimmed and case-insensitive");
    f.betaKey.clear();

    check(steamBuildIsOutdated("100", "", "101"), "plain numbers compare numerically");
    check(steamBuildIsOutdated("9", "", "10") && !steamBuildIsOutdated("10", "", "9"), "numeric, not lexicographic");
    check(!steamBuildIsOutdated("12a", "", "13") && !steamBuildIsOutdated("12", "", "1e3") && !steamBuildIsOutdated("-1", "", "5"),
          "a non-numeric id is never compared");
    check(!steamBuildIsOutdated("1", "", "99999999999999999999"), "an id too long for a 64-bit number is refused, not wrapped");

    // Not installed: flags and builds mean nothing.
    SteamTitleFacts n;
    n.owned = true;
    n.stateFlags = 6;
    n.latestBuildId = "5";
    n.installedBuildId = "1";
    check(steamTitleState(n).state == SteamTitleState::NotInstalled, "an uninstalled title is never 'update available'");
}

void unavailableTests() {
    struct Case { SteamUnavailableReason reason; const char* text; };
    const Case cases[] = {
        {SteamUnavailableReason::SteamMissing, "Steam is not installed on this PC"},
        {SteamUnavailableReason::SignedOut, "Needs Steam to be signed in"},
        {SteamUnavailableReason::Offline, "Steam is offline"},
        {SteamUnavailableReason::NotConfirmed, "Steam did not confirm this title started"},
        {SteamUnavailableReason::AccountMismatch, "Steam is signed in as a different account"},
        {SteamUnavailableReason::ManifestError, "Steam's install record for this title could not be read"},
    };
    for (const auto& c : cases) {
        auto f = installed();
        f.unavailable = c.reason;
        const auto view = steamTitleState(f);
        check(view.state == SteamTitleState::Unavailable && view.primary == SteamTitlePrimary::ShowReason && view.reason == c.reason,
              "unavailable: Cross shows the reason");
        checkText(view.detail, c.text, "unavailable: the reason is named in the user's words");
    }
    auto f = installed();
    f.unavailable = SteamUnavailableReason::DiskSpace;
    f.driveName = "D:";
    checkText(steamTitleState(f).detail, "Not enough disk space on D:", "disk space names the drive");
    f.driveName.clear();
    checkText(steamTitleState(f).detail, "Not enough disk space", "disk space without a known drive");
    check(steamUnavailableText(SteamUnavailableReason::None).isEmpty(), "no reason, no text");
    check(steamTitleState(installed()).reason == SteamUnavailableReason::None, "a title that is not unavailable carries no reason");
}

void rowDetailTests() {
    SteamTitleFacts notInstalled;
    notInstalled.owned = true;
    checkText(steamTitleRowDetail(steamTitleState(notInstalled), ""), "Not installed", "row: not installed, no label");
    checkText(steamTitleRowDetail(steamTitleState(notInstalled), "Favorites"), "Favorites - Not installed", "row: not installed keeps the old 'Label - Not installed' form");
    checkText(steamTitleRowDetail(steamTitleState(installed()), ""), "", "row: installed, no label, nothing");
    checkText(steamTitleRowDetail(steamTitleState(installed()), "Favorites"), "Favorites", "row: installed shows only its collection label");
    auto upd = installed();
    upd.stateFlags = 6;
    checkText(steamTitleRowDetail(steamTitleState(upd), ""), "Update required", "row: update required, no label");
    checkText(steamTitleRowDetail(steamTitleState(upd), "Favorites"), "Favorites - Update required", "row: update required after the label");
    auto busy = installed();
    busy.queue = SteamQueueState::Active;
    busy.queueFraction = 0.25;
    checkText(steamTitleRowDetail(steamTitleState(busy), "Favorites"), "Updating 25%", "row: a live state replaces the label");
    checkText(steamTitleRowDetail(steamTitleState({}), "Favorites"), "", "row: a store item has no row text");
}

QByteArray manifest(int id, const char* flags, const char* build, const char* betaKey) {
    QByteArray text = "\"AppState\"\n{\n\t\"appid\"\t\t\"" + QByteArray::number(id) + "\"\n\t\"name\"\t\t\"Fixture " + QByteArray::number(id) +
                      "\"\n\t\"StateFlags\"\t\t\"" + flags + "\"\n\t\"installdir\"\t\t\"Dir" + QByteArray::number(id) + "\"\n";
    if (*build) text += QByteArray("\t\"buildid\"\t\t\"") + build + "\"\n";
    if (*betaKey) text += QByteArray("\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\t\"english\"\n\t\t\"BetaKey\"\t\t\"") + betaKey + "\"\n\t}\n";
    text += "}\n";
    return text;
}

void manifestTests() {
    const QString root = scratchRoot + QStringLiteral("/manifest-root");
    QDir(root).removeRecursively();
    writeFile(root + "/steamapps/appmanifest_7001.acf", manifest(7001, "4", "1000", ""));
    writeFile(root + "/steamapps/appmanifest_7002.acf", manifest(7002, "6", "2000", ""));
    writeFile(root + "/steamapps/appmanifest_7003.acf", manifest(7003, "4", "3000", "beta"));
    writeFile(root + "/steamapps/appmanifest_7004.acf", manifest(7004, "1026", "4000", ""));   // downloading: no bit 4, not installed
    for (const int id : {7001, 7002, 7003, 7004}) QDir().mkpath(root + "/steamapps/common/Dir" + QString::number(id));
    const auto scan = scanSteam(root);
    const SteamGame* g1 = nullptr;
    const SteamGame* g2 = nullptr;
    const SteamGame* g3 = nullptr;
    bool has4 = false;
    for (const auto& g : scan.games) {
        if (g.appId == "7001") g1 = &g;
        if (g.appId == "7002") g2 = &g;
        if (g.appId == "7003") g3 = &g;
        if (g.appId == "7004") has4 = true;
    }
    check(g1 && g2 && g3, "the three complete manifests are scanned");
    check(!has4, "a manifest without the installed bit is not an installed game");
    check(g1 && g1->stateFlags == 4 && g1->buildId == "1000" && g1->betaKey.isEmpty(), "scan: flags 4, build id, no beta key");
    check(g2 && g2->stateFlags == 6, "scan: flags 6 (Update Required) are carried");
    check(g3 && g3->betaKey == "beta", "scan: UserConfig BetaKey is carried");

    // The shell's path from a scanned game to a row: facts built from the game, the reducer, the row text.
    const auto factsFor = [](const SteamGame& g, const QString& latest) {
        SteamTitleFacts f;
        f.owned = f.installed = true;
        f.stateFlags = g.stateFlags;
        f.installedBuildId = g.buildId;
        f.betaKey = g.betaKey;
        f.latestBuildId = latest;
        return f;
    };
    if (g1 && g2 && g3) {
        check(steamTitleState(factsFor(*g1, "1000")).state == SteamTitleState::Installed, "scanned game, same public build: Installed");
        check(steamTitleState(factsFor(*g1, "1001")).state == SteamTitleState::UpdateAvailable, "scanned game, newer public build: Update available");
        check(steamTitleState(factsFor(*g2, "")).state == SteamTitleState::UpdateAvailable, "scanned game with Update Required: Update available with no appinfo");
        check(steamTitleState(factsFor(*g3, "3001")).state == SteamTitleState::Installed, "scanned beta game: not compared with the public build");
    }
    QDir(root).removeRecursively();
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    qputenv("XMB_STEAM_REGISTRY", "0");   // never read the real Steam registry
    qunsetenv("XMB_STEAM_ROOT");
    scratchRoot = QDir::fromNativeSeparators(argc > 1 ? QString::fromLocal8Bit(argv[1])
                                                       : QDir::current().filePath(QStringLiteral("steam-title-scratch")));
    QDir(scratchRoot).removeRecursively();
    QDir().mkpath(scratchRoot);
    if (!QFileInfo(scratchRoot).isDir()) {
        std::fprintf(stderr, "cannot create the scratch directory %s\n", qPrintable(scratchRoot));
        return 2;
    }
    stateTableTests();
    precedenceTests();
    updateTests();
    unavailableTests();
    rowDetailTests();
    manifestTests();
    QDir(scratchRoot).removeRecursively();
    std::printf("steam title state tests: %d check(s), %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}

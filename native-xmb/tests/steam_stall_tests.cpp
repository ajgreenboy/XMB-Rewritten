// Steam launch stall (src/steam_stall.h pure core, src/steam_stall_win.h window work).
//   xmb-steam-stall-tests                          the pure state machine and window selection on a fake clock
//   xmb-steam-stall-tests <standin.exe> <scratch>  also the Win32 part: a window of ANOTHER process (the stand-in) is
//                                                  found by its owning pid and brought over a fullscreen topmost
//                                                  XMB-like window, then the XMB is put back
#include "steam_stall.h"
#include "steam_stall_win.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace xmb::steamstall;

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static Facts started() { Facts f; f.registryAppSeen = true; return f; }
static Facts window(bool fresh, int count, bool xmbFront = false) { Facts f; f.steamWindows = count; f.newSteamWindow = fresh; f.xmbForeground = xmbFront; return f; }

static WindowFacts win(uint64_t h, uint32_t pid, const char* title, int w = 640, int hgt = 300) {
    WindowFacts f;
    f.hwnd = h; f.pid = pid; f.title = title; f.visible = true; f.width = w; f.height = hgt; f.className = "SDL_app";
    return f;
}

static void timingTests() {
    CHECK(Timing().stallAfterMs == 8000);
    CHECK(Timing::fromText("").stallAfterMs == 8000);
    CHECK(Timing::fromText("3000").stallAfterMs == 3000);
    CHECK(Timing::fromText("500").stallAfterMs == 500);
    CHECK(Timing::fromText("499").stallAfterMs == 8000);
    CHECK(Timing::fromText("600001").stallAfterMs == 8000);
    CHECK(Timing::fromText("12x").stallAfterMs == 8000);
    CHECK(Timing::fromText("-5").stallAfterMs == 8000);
    CHECK(Timing::fromText("99999999999").stallAfterMs == 8000);
    CHECK(Timing::fromText("0").stallAfterMs == 0 && !Timing::fromText("0").enabled());
}

static void machineTests() {
    {   // A title that starts normally inside the threshold never fires, and its timing events are logged once each.
        Machine m;
        m.begin(1000);
        CHECK(m.phase() == Machine::Phase::Watching && m.wantsFacts(1000));
        CHECK(!m.observe(2000, Facts{}).dropCover);
        Step s = m.observe(3500, started());
        CHECK(s.has(Event::RegistrySeen) && !s.raise && !s.dropCover && !s.release && !s.toast);
        CHECK(m.at(Event::RegistrySeen) == 2500);
        CHECK(m.phase() == Machine::Phase::Started);
        Facts f = started(); f.processSeen = true;
        s = m.observe(4000, f);
        CHECK(s.has(Event::ProcessSeen) && !s.has(Event::RegistrySeen) && m.at(Event::ProcessSeen) == 3000);
        f.windowSeen = true;
        s = m.observe(5000, f);
        CHECK(s.has(Event::WindowSeen) && m.at(Event::WindowSeen) == 4000);
        CHECK(!m.wantsFacts(5000));
        CHECK(!m.observe(60000, Facts{}).dropCover);   // even much later: nothing fires
    }
    {   // Not started within the threshold: stalled exactly at the threshold, cover dropped, windows raised.
        Machine m;
        m.begin(0);
        CHECK(!m.observe(7999, Facts{}).dropCover);
        Step s = m.observe(8000, window(true, 1));
        CHECK(s.has(Event::Stalled) && s.dropCover && s.raise && s.has(Event::Raised));
        CHECK(m.phase() == Machine::Phase::Stalled && m.holding() && m.raised());
        CHECK(m.at(Event::Stalled) == 8000 && m.at(Event::Raised) == 8000);
        s = m.observe(9000, window(false, 1));   // held while Steam's window stays up
        CHECK(!s.release && !s.raise && !s.dropCover && !s.has(Event::Stalled));
        s = m.observe(12000, window(false, 0));  // the owner answers; the window closes: the XMB is put back
        CHECK(s.release && s.releaseReason == ReleaseReason::SteamWindowClosed && !m.holding());
        CHECK(!m.observe(13000, window(true, 1)).raise);   // released: no more raising
    }
    {   // Title starts while Steam's window is up: released, reason title started.
        Machine m;
        m.begin(0);
        m.observe(8000, window(true, 1));
        Step s = m.observe(15000, started());
        CHECK(s.release && s.releaseReason == ReleaseReason::TitleStarted && s.has(Event::RegistrySeen));
        CHECK(m.phase() == Machine::Phase::Released);
    }
    {   // The owner returns to the XMB themselves: released only after the grace.
        Machine m;
        m.begin(0);
        m.observe(8000, window(true, 1));
        CHECK(!m.observe(9000, window(false, 1, true)).release);
        CHECK(!m.observe(9999, window(false, 1, true)).release);
        Step s = m.observe(10000, window(false, 1, true));
        CHECK(s.release && s.releaseReason == ReleaseReason::UserReturned);
    }
    {   // A second Steam window appearing later is raised too, without a second Raised event.
        Machine m;
        m.begin(0);
        m.observe(8000, window(true, 1));
        Step s = m.observe(9000, window(true, 2));
        CHECK(s.raise && !s.has(Event::Raised));
    }
    {   // No Steam window can be found: one toast, no raise; found later: raised then.
        Machine m;
        m.begin(0);
        Step s = m.observe(8000, window(false, 0));
        CHECK(s.dropCover && !s.raise && s.toast);
        CHECK(!m.observe(9000, window(false, 0)).toast);
        CHECK(!m.observe(10000, window(false, 0)).release);
        s = m.observe(11000, window(true, 1));
        CHECK(s.raise && !s.toast && m.raised());
        // A stall that never found a window holds nothing: when the title starts there is nothing to put back.
        Machine n;
        n.begin(0);
        n.observe(8000, window(false, 0));
        s = n.observe(9000, started());
        CHECK(!s.release && n.phase() == Machine::Phase::Started);
    }
    {   // An update before the title runs pins the clock; the stall counts from the end of the update.
        Machine m;
        m.begin(0);
        Facts u; u.updating = true;
        for (int64_t t = 1000; t <= 60000; t += 1000) CHECK(!m.observe(t, u).dropCover);
        CHECK(!m.observe(67000, Facts{}).dropCover);
        CHECK(m.observe(68000, Facts{}).dropCover);
    }
    {   // The launch ends while held: released with the launch-ended reason. Ending an unraised stall releases nothing.
        Machine m;
        m.begin(0);
        m.observe(8000, window(true, 1));
        Step s = m.end();
        CHECK(s.release && s.releaseReason == ReleaseReason::LaunchEnded);
        CHECK(!m.end().release);
        Machine n;
        n.begin(0);
        n.observe(8000, window(false, 0));
        CHECK(!n.end().release);
    }
    {   // Disabled (XMB_STEAM_STALL_MS=0): never watches.
        Machine m(Timing::fromText("0"));
        m.begin(0);
        CHECK(m.phase() == Machine::Phase::Idle && !m.wantsFacts(0));
        CHECK(!m.observe(100000, Facts{}).dropCover);
    }
    {   // Configurable threshold.
        Machine m(Timing::fromText("1500"));
        m.begin(0);
        CHECK(!m.observe(1499, Facts{}).dropCover);
        CHECK(m.observe(1500, Facts{}).dropCover);
    }
    {   // Begin again resets everything (a second launch).
        Machine m;
        m.begin(0);
        m.observe(8000, window(true, 1));
        m.begin(20000);
        CHECK(m.phase() == Machine::Phase::Watching && !m.raised() && m.at(Event::Stalled) < 0);
        CHECK(!m.observe(27000, Facts{}).dropCover);
    }
}

static void selectionTests() {
    const std::vector<uint32_t> steam{100, 200};
    {   // Only Steam's pids; sizes; plumbing; titled dialogs ahead of the main window.
        WindowFacts main = win(1, 100, "Steam");
        WindowFacts dialog = win(2, 100, "Steam - Cloud Sync", 500, 240); dialog.owned = true;
        WindowFacts game = win(3, 999, "A Game");
        WindowFacts tiny = win(4, 100, "x", 1, 1);
        WindowFacts plumbing = win(5, 200, "", 300, 200); plumbing.className = "Chrome_SystemMessageWindow";
        WindowFacts helperDialog = win(6, 200, "", 400, 200); helperDialog.owned = true;
        WindowFacts tool = win(7, 100, "tray", 300, 200); tool.toolWindow = true;
        WindowFacts cloaked = win(8, 100, "Steam (other desktop)"); cloaked.cloaked = true;
        WindowFacts surface = win(9, 200, "", 1920, 1080);
        const auto got = selectWindows({main, tiny, game, plumbing, surface, dialog, tool, cloaked, helperDialog}, steam);
        CHECK((got == std::vector<uint64_t>{2, 1, 6}));
    }
    {   // Hidden windows are not taken while a visible one qualifies; the sweep-hidden ones are the fallback.
        WindowFacts shown = win(1, 100, "Steam");
        WindowFacts hid = win(2, 100, "Steam - Cloud Sync"); hid.visible = false; hid.hiddenByUs = true;
        WindowFacts plain = win(3, 100, "Other"); plain.visible = false;
        CHECK((selectWindows({shown, hid, plain}, steam) == std::vector<uint64_t>{1}));
        CHECK((selectWindows({hid, plain}, steam) == std::vector<uint64_t>{2}));
        CHECK(selectWindows({plain}, steam).empty());
    }
    CHECK(selectWindows({win(1, 100, "Steam")}, {}).empty());
    CHECK(selectWindows({}, steam).empty());
}

#ifdef _WIN32
static void pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
static void waitFor(int ms) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(ms);
    while (GetTickCount64() < end) { pump(); Sleep(10); }
}
static LRESULT CALLBACK xmbProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

static std::string readAll(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
    char buf[256]{};
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    return std::string(buf, n);
}
static uint64_t id(HWND h) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(h)); }
static HWND hw(uint64_t v) { return reinterpret_cast<HWND>(static_cast<uintptr_t>(v)); }

// The part that needs a desktop: a fullscreen topmost "XMB" in this process covers a dialog owned by another process.
static void windowTests(const std::wstring& standin, const std::wstring& scratch) {
    CreateDirectoryW(scratch.c_str(), nullptr);
    const std::wstring ready = scratch + L"\\ready.txt";
    DeleteFileW(ready.c_str());
    WNDCLASSW wc{};
    wc.lpfnWndProc = xmbProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"XmbStallXmbLike";
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassW(&wc);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + standin + L"\" --title \"Steam - Cloud Sync\" --max-seconds 40 --ready-file \"" + ready + L"\"";
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::printf("FAIL: could not start the stand-in (%lu)\n", GetLastError());
        ++failures;
        return;
    }
    std::string info;
    for (int i = 0; i < 100 && info.empty(); ++i) { waitFor(50); info = readAll(ready); }
    CHECK(!info.empty());
    unsigned long long dialogHwnd = 0;
    if (sscanf_s(info.c_str(), "hwnd=%llx", &dialogHwnd) != 1) dialogHwnd = 0;
    CHECK(dialogHwnd != 0);

    // The XMB-like window: frameless, covering the whole primary monitor, topmost, and in front.
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND xmb = CreateWindowExW(WS_EX_TOPMOST, L"XmbStallXmbLike", L"XMB-like", WS_POPUP | WS_VISIBLE, 0, 0, sw, sh, nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(xmb != nullptr);
    if (!xmb || !dialogHwnd) { TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return; }
    const uint64_t xmbId = id(xmb);
    SetForegroundWindow(xmb);
    waitFor(300);
    CHECK(isAbove(xmbId, dialogHwnd));                      // the dialog is hidden behind the XMB: the bug

    // Find it by owning pid (and not the stand-in's invisible and tiny plumbing windows).
    const std::vector<uint32_t> pids{pi.dwProcessId};
    const auto facts = enumerateWindows(pids);
    CHECK(facts.size() >= 3);
    const auto picked = selectWindows(facts, pids);
    CHECK(picked.size() == 1 && picked[0] == dialogHwnd);
    CHECK(enumerateWindows({pi.dwProcessId + 1}).empty());

    // Lower the XMB and bring the dialog forward.
    const XmbState state = lowerXmb(xmbId);
    CHECK(state.wasTopmost && state.lowered);
    CHECK((GetWindowLongPtrW(xmb, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0);
    bool foreground = false;
    const int n = raiseWindows(picked, &foreground);
    waitFor(300);
    CHECK(n == 1);
    CHECK(isAbove(dialogHwnd, xmbId));                      // the dialog is now in front of the fullscreen XMB
    CHECK(WindowFromPoint(POINT{sw / 2, sh / 2}) == hw(dialogHwnd));
    std::printf("info: dialog holds the foreground after the raise: %d\n", foreground ? 1 : 0);
    CHECK(foreground && belongsToForegroundProcess(pi.dwProcessId));

    // Put the XMB back: topmost again, in front of the (still open) dialog once the shell hands it the foreground.
    restoreXmb(xmbId, state);
    CHECK((GetWindowLongPtrW(xmb, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    CHECK(isAbove(xmbId, dialogHwnd));
    SetForegroundWindow(xmb);
    waitFor(200);
    CHECK(isForeground(xmbId));

    // A hidden window (the sweep hid it): selected only as the fallback, shown again by the raise.
    HWND dialog = hw(dialogHwnd);
    ShowWindow(dialog, SW_HIDE);
    waitFor(100);
    CHECK(selectWindows(enumerateWindows(pids), pids).empty());
    const auto fallback = selectWindows(enumerateWindows(pids, {dialogHwnd}), pids);
    CHECK(fallback.size() == 1 && fallback[0] == dialogHwnd);
    lowerXmb(xmbId);
    raiseWindows(fallback, nullptr);
    waitFor(200);
    CHECK(IsWindowVisible(dialog) != FALSE && isAbove(dialogHwnd, xmbId));

    DestroyWindow(xmb);
    TerminateProcess(pi.hProcess, 0);
    WaitForSingleObject(pi.hProcess, 2000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}
#endif

int main(int argc, char** argv) {
    timingTests();
    machineTests();
    selectionTests();
#ifdef _WIN32
    if (argc >= 3) {
        auto widen = [](const char* s) { return std::wstring(s, s + std::char_traits<char>::length(s)); };
        windowTests(widen(argv[1]), widen(argv[2]));
    }
#else
    (void)argc; (void)argv;
#endif
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

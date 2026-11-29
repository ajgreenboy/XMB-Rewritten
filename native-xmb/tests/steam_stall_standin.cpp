// A stand-in for "Steam waiting on a dialog" (steam_stall_tests.cpp, work/steam-stall-e2e.ts), never shipped. A process of
// its own puts up a dialog-like top-level window, plus the kind of invisible plumbing windows a real client also owns,
// so the tests prove that a window from ANOTHER process can be found by its owning pid and brought over a fullscreen
// topmost window. Answering it (Enter, Escape, a click on it, or --close-after-ms) closes it; --then-run starts a
// program afterwards, the way Steam starts the title once its dialog is answered.
//
//   --title TEXT            the dialog's title (default "Steam - Cloud Sync")
//   --close-after-ms N      close the dialog N ms after it was shown (default: wait for the owner)
//   --then-run PATH         start PATH (no arguments) once the dialog is closed
//   --max-seconds N         leave on its own after N seconds (default 60)
//   --ready-file PATH       written once the dialog is on screen: "hwnd=<hex> pid=<pid>"
//   --no-dialog             stay alive with no window at all (a client whose dialog cannot be found)
//   --probe                 every 100 ms log what is on top over the centre of the screen and whether this is the foreground
//   --log PATH              append "shown at=<ms>", "closed at=<ms>", "probe ..." (ms since the Unix epoch)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <string>

namespace {
std::wstring g_log;
HWND g_dialog = nullptr;

long long epochMs() {
    FILETIME ft{};
    GetSystemTimePreciseAsFileTime(&ft);
    ULARGE_INTEGER v{};
    v.LowPart = ft.dwLowDateTime;
    v.HighPart = ft.dwHighDateTime;
    return static_cast<long long>((v.QuadPart - 116444736000000000ULL) / 10000ULL);
}
void logLine(const char* what) {
    if (g_log.empty()) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_log.c_str(), L"ab") != 0 || !f) return;
    std::fprintf(f, "%s at=%lld\n", what, epochMs());
    std::fclose(f);
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_KEYDOWN:
        if (w == VK_RETURN || w == VK_ESCAPE) DestroyWindow(h);
        return 0;
    case WM_LBUTTONDOWN: DestroyWindow(h); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT r{};
        GetClientRect(h, &r);
        HBRUSH brush = CreateSolidBrush(RGB(30, 70, 120));
        FillRect(dc, &r, brush);
        DeleteObject(brush);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        if (h == g_dialog) PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(h, m, w, l);
    }
}
bool hasFlag(int argc, wchar_t** argv, const wchar_t* name) {
    for (int i = 1; i < argc; ++i) if (std::wstring(argv[i]) == name) return true;
    return false;
}
// The monitor the launching XMB is on: the one its largest visible window (the parent process's) mostly covers. The XMB's
// launch cover spans that monitor, so that is where this dialog opens and what the probe looks at. Primary when there is no
// parent window (the unit tests run it bare), which is also the whole answer on a one-monitor machine.
RECT targetMonitor() {
    DWORD parent = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W e{};
        e.dwSize = sizeof(e);
        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
            if (e.th32ProcessID == GetCurrentProcessId()) { parent = e.th32ParentProcessID; break; }
        CloseHandle(snap);
    }
    struct Best { DWORD pid; HWND hwnd; long long area; } best{parent, nullptr, 0};
    if (parent) EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* b = reinterpret_cast<Best*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        RECT r{};
        if (pid != b->pid || !IsWindowVisible(h) || !GetWindowRect(h, &r)) return TRUE;
        const long long area = static_cast<long long>(r.right - r.left) * (r.bottom - r.top);
        if (area > b->area) { b->area = area; b->hwnd = h; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&best));
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(best.hwnd ? MonitorFromWindow(best.hwnd, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    return mi.rcMonitor;
}
// The topmost visible window whose rectangle holds the point: what the owner would see there.
void probeTop(int x, int y) {
    if (g_log.empty()) return;
    HWND top = nullptr;
    for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (!IsWindowVisible(w)) continue;
        RECT r{};
        if (!GetWindowRect(w, &r) || x < r.left || x >= r.right || y < r.top || y >= r.bottom) continue;
        top = w;
        break;
    }
    wchar_t title[128]{};
    if (top) GetWindowTextW(top, title, 127);
    char text[256]{};
    WideCharToMultiByte(CP_UTF8, 0, title, -1, text, 255, nullptr, nullptr);
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_log.c_str(), L"ab") != 0 || !f) return;
    std::fprintf(f, "probe at=%lld top=\"%s\" me=%d foreground=%d\n", epochMs(), text, top == g_dialog ? 1 : 0, GetForegroundWindow() == g_dialog ? 1 : 0);
    std::fclose(f);
}
std::wstring argValue(int argc, wchar_t** argv, const wchar_t* name, const wchar_t* fallback = L"") {
    for (int i = 1; i + 1 < argc; ++i) if (std::wstring(argv[i]) == name) return argv[i + 1];
    return fallback;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const std::wstring title = argValue(argc, argv, L"--title", L"Steam - Cloud Sync");
    const std::wstring thenRun = argValue(argc, argv, L"--then-run");
    const std::wstring readyFile = argValue(argc, argv, L"--ready-file");
    g_log = argValue(argc, argv, L"--log");
    const int closeAfter = _wtoi(argValue(argc, argv, L"--close-after-ms", L"0").c_str());
    const int maxSeconds = _wtoi(argValue(argc, argv, L"--max-seconds", L"60").c_str());

    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"XmbStallStandin";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);

    // Plumbing a real client also owns: a zero-size invisible window and a tiny tool window. Neither may be selected.
    CreateWindowExW(0, L"XmbStallStandin", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    CreateWindowExW(WS_EX_TOOLWINDOW, L"XmbStallStandin", L"", WS_POPUP | WS_VISIBLE, 0, 0, 24, 24, nullptr, nullptr, inst, nullptr);

    const RECT mon = targetMonitor();
    const int cx = (mon.left + mon.right) / 2, cy = (mon.top + mon.bottom) / 2;
    const int w = 640, h = 300;
    // Not topmost and not activated by the app itself, as a real Steam dialog: whoever is in front stays in front.
    const bool noDialog = hasFlag(argc, argv, L"--no-dialog");
    const bool probe = hasFlag(argc, argv, L"--probe");
    g_dialog = noDialog ? nullptr : CreateWindowExW(0, L"XmbStallStandin", title.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                               cx - w / 2, cy - h / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!g_dialog && !noDialog) return 2;
    if (g_dialog) {
        ShowWindow(g_dialog, SW_SHOWNOACTIVATE);
        UpdateWindow(g_dialog);
    }
    logLine(noDialog ? "alive" : "shown");
    if (!readyFile.empty()) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, readyFile.c_str(), L"wb") == 0 && f) {
            std::fprintf(f, "hwnd=%llx pid=%lu\n", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_dialog)), GetCurrentProcessId());
            std::fclose(f);
        }
    }
    const ULONGLONG start = GetTickCount64();
    const ULONGLONG shownAt = start;
    ULONGLONG lastProbe = 0;
    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) goto done;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const ULONGLONG now = GetTickCount64();
        if (probe && now - lastProbe >= 100) { lastProbe = now; probeTop(cx, cy); }
        if (closeAfter > 0 && now - shownAt >= static_cast<ULONGLONG>(closeAfter) && g_dialog && IsWindow(g_dialog)) DestroyWindow(g_dialog);
        if (noDialog && closeAfter > 0 && now - shownAt >= static_cast<ULONGLONG>(closeAfter)) break;
        if (now - start >= static_cast<ULONGLONG>(maxSeconds) * 1000) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    }
done:
    logLine("closed");
    if (!thenRun.empty()) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring cmd = L"\"" + thenRun + L"\"";
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    return 0;
}

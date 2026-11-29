#include "steam_stall_win.h"
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#endif

namespace xmb::steamstall {

#ifdef _WIN32
namespace {
HWND H(uint64_t v) { return reinterpret_cast<HWND>(static_cast<uintptr_t>(v)); }
std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    s.resize(static_cast<size_t>(n) - 1);
    return s;
}
struct EnumCtx {
    const std::vector<uint32_t>* pids;
    const std::vector<uint64_t>* hidden;
    std::vector<WindowFacts> out;
};
}

std::vector<WindowFacts> enumerateWindows(const std::vector<uint32_t>& pids, const std::vector<uint64_t>& hiddenByUs) {
    EnumCtx ctx{&pids, &hiddenByUs, {}};
    if (pids.empty()) return ctx.out;
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (std::find(c->pids->begin(), c->pids->end(), static_cast<uint32_t>(pid)) == c->pids->end()) return TRUE;
        WindowFacts f;
        f.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(h));
        f.pid = pid;
        wchar_t text[256]{};
        GetWindowTextW(h, text, 255);
        f.title = narrow(text);
        wchar_t cls[128]{};
        GetClassNameW(h, cls, 127);
        f.className = narrow(cls);
        f.visible = IsWindowVisible(h) != FALSE;
        f.owned = GetWindow(h, GW_OWNER) != nullptr;
        f.toolWindow = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0;
        BOOL cloaked = FALSE;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) f.cloaked = cloaked != FALSE;
        f.hiddenByUs = std::find(c->hidden->begin(), c->hidden->end(), f.hwnd) != c->hidden->end();
        RECT r{};
        if (GetWindowRect(h, &r)) { f.width = r.right - r.left; f.height = r.bottom - r.top; }
        // A window the sweep hid with SW_HIDE has no size problem: its rectangle is kept.
        c->out.push_back(std::move(f));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.out;
}

XmbState lowerXmb(uint64_t xmbHwnd) {
    XmbState s;
    HWND w = H(xmbHwnd);
    if (!w || !IsWindow(w)) return s;
    s.wasTopmost = (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    if (s.wasTopmost) {
        SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        s.lowered = true;
    }
    return s;
}

int raiseWindows(const std::vector<uint64_t>& windows, bool* foregroundOut) {
    if (foregroundOut) *foregroundOut = false;
    int raised = 0;
    const HWND foreground = GetForegroundWindow();
    const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD thisThread = GetCurrentThreadId();
    const bool attached = foregroundThread && foregroundThread != thisThread && AttachThreadInput(thisThread, foregroundThread, TRUE);
    for (size_t i = windows.size(); i-- > 0;) {   // best last, so it ends on top
        HWND w = H(windows[i]);
        if (!w || !IsWindow(w)) continue;
        if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
        else if (!IsWindowVisible(w)) ShowWindow(w, SW_SHOW);
        SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        BringWindowToTop(w);
        ++raised;
    }
    if (!windows.empty()) {
        HWND best = H(windows.front());
        if (IsWindow(best)) {
            SetForegroundWindow(best);
            SetActiveWindow(best);
            if (foregroundOut) *foregroundOut = GetForegroundWindow() == best;
        }
    }
    if (attached) AttachThreadInput(thisThread, foregroundThread, FALSE);
    return raised;
}

void restoreXmb(uint64_t xmbHwnd, const XmbState& state) {
    HWND w = H(xmbHwnd);
    if (!w || !IsWindow(w) || !state.lowered) return;
    SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool isForeground(uint64_t hwnd) { return hwnd && GetForegroundWindow() == H(hwnd); }

bool belongsToForegroundProcess(uint32_t pid) {
    const HWND f = GetForegroundWindow();
    if (!f) return false;
    DWORD p = 0;
    GetWindowThreadProcessId(f, &p);
    return p == pid;
}

ForegroundInfo foregroundInfo() {
    ForegroundInfo info;
    const HWND f = GetForegroundWindow();
    if (!f) return info;
    DWORD p = 0;
    GetWindowThreadProcessId(f, &p);
    info.pid = p;
    wchar_t text[256]{};
    GetWindowTextW(f, text, 255);
    info.title = narrow(text);
    return info;
}

bool activateWindow(uint64_t hwnd) {
    bool foreground = false;
    raiseWindows({hwnd}, &foreground);
    return foreground;
}

bool isAbove(uint64_t upper, uint64_t lower) {
    for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == H(upper)) return true;
        if (w == H(lower)) return false;
    }
    return false;
}
#else
std::vector<WindowFacts> enumerateWindows(const std::vector<uint32_t>&, const std::vector<uint64_t>&) { return {}; }
XmbState lowerXmb(uint64_t) { return {}; }
int raiseWindows(const std::vector<uint64_t>&, bool* foreground) { if (foreground) *foreground = false; return 0; }
void restoreXmb(uint64_t, const XmbState&) {}
bool isForeground(uint64_t) { return false; }
bool belongsToForegroundProcess(uint32_t) { return false; }
bool isAbove(uint64_t, uint64_t) { return false; }
ForegroundInfo foregroundInfo() { return {}; }
bool activateWindow(uint64_t) { return false; }
#endif

}  // namespace xmb::steamstall

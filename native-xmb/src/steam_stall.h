#pragma once
// Steam launch stall (audit/STEAM-LAUNCH-STALL.md): `steam -applaunch <id>` sometimes makes Steam put up a modal dialog
// of its own (Steam Cloud out of sync, an update prompt, a missing-file notice) and WAIT for the user before it starts
// the title. The XMB's black launch cover and its fullscreen window hide that dialog, so nobody can answer it and the
// title never starts. This header is the pure part of the answer: when a launch counts as stalled, what the shell
// should do next, and which of Steam's windows are worth bringing forward. No Qt, no Win32, no clock of its own;
// the shell feeds it observations and acts on what it returns (steam_stall_win.h does the window work).
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace xmb::steamstall {

// ---- Timing -----------------------------------------------------------------------------------------------------
struct Timing {
    int64_t stallAfterMs = 8000;     // a title not started this long after the command was sent is stalled on Steam
    int64_t returnGraceMs = 2000;    // after Steam's window was raised, the XMB being foreground again this long means the owner came back
    static constexpr int64_t kMinMs = 500;
    static constexpr int64_t kMaxMs = 600000;
    bool enabled() const { return stallAfterMs > 0; }

    // XMB_STEAM_STALL_MS (scripted-run seam and the owner's escape hatch): digits only, kMinMs..kMaxMs; "0" turns the
    // feature off; anything else is ignored and the default stays.
    static Timing fromText(const std::string& text) {
        Timing t;
        if (text.empty() || text.size() > 9) return t;
        int64_t value = 0;
        for (const char c : text) {
            if (c < '0' || c > '9') return t;
            value = value * 10 + (c - '0');
        }
        if (value == 0) t.stallAfterMs = 0;
        else if (value >= kMinMs && value <= kMaxMs) t.stallAfterMs = value;
        return t;
    }
};

// ---- Observations in, steps out -----------------------------------------------------------------------------------
struct Facts {
    bool registryAppSeen = false;    // Steam's registry names the launched app as running (RunningAppID / Running flag)
    bool processSeen = false;        // a process of the title is running (from its install folder, or the shortcut's exe)
    bool windowSeen = false;         // one of those processes has a window
    bool updating = false;           // Steam reports the title updating: progress, not a stall
    // Only read while stalled:
    int steamWindows = 0;            // Steam windows that could be brought forward right now (selectWindows())
    bool newSteamWindow = false;     // one of them has not been raised yet
    bool xmbForeground = false;      // the XMB is the foreground window
};

enum class Event : unsigned {
    RegistrySeen = 1u << 0,
    ProcessSeen = 1u << 1,
    WindowSeen = 1u << 2,
    Stalled = 1u << 3,
    Raised = 1u << 4,
};
enum class ReleaseReason { None, TitleStarted, SteamWindowClosed, UserReturned, LaunchEnded };
inline const char* releaseReasonName(ReleaseReason r) {
    switch (r) {
    case ReleaseReason::TitleStarted: return "the title started";
    case ReleaseReason::SteamWindowClosed: return "Steam's window was answered or closed";
    case ReleaseReason::UserReturned: return "the owner returned to the XMB";
    case ReleaseReason::LaunchEnded: return "the launch ended";
    default: return "none";
    }
}

struct Step {
    unsigned events = 0;                         // Event bits that happened for the first time in this observation
    bool dropCover = false;                      // take the black launch cover off (first stalled observation)
    bool raise = false;                          // bring the selected Steam windows forward (lower the XMB first)
    bool toast = false;                          // no Steam window could be found: say that Steam is waiting
    bool release = false;                        // put the XMB back (topmost state, foreground, input)
    ReleaseReason releaseReason = ReleaseReason::None;
    bool has(Event e) const { return (events & static_cast<unsigned>(e)) != 0; }
};

class Machine {
public:
    enum class Phase { Idle, Watching, Started, Stalled, Released, Ended };

    explicit Machine(Timing timing = {}) : t_(timing) {}
    const Timing& timing() const { return t_; }
    Phase phase() const { return phase_; }
    bool raised() const { return raised_; }
    // Milliseconds from begin() at which an event first happened; -1 = not (yet).
    int64_t at(Event e) const { return seenAt_[index(e)]; }

    // The `steam -applaunch` command was just sent.
    void begin(int64_t now) {
        *this = Machine(t_);
        if (!t_.enabled()) return;
        phase_ = Phase::Watching;
        t0_ = now;
        beginAt_ = now;
    }
    // Facts are worth gathering: watching, stalled, or started with timing events still to log (for a minute).
    bool wantsFacts(int64_t now) const {
        switch (phase_) {
        case Phase::Watching: case Phase::Stalled: return true;
        case Phase::Started: return now - beginAt_ < 60000 && (seenAt_[0] < 0 || seenAt_[1] < 0 || seenAt_[2] < 0);
        default: return false;
        }
    }
    bool wantsWindows() const { return phase_ == Phase::Stalled; }
    bool active() const { return phase_ == Phase::Watching || phase_ == Phase::Stalled; }
    // The shell keeps the Steam window handling suspended (no hiding) while this holds.
    bool holding() const { return phase_ == Phase::Stalled; }

    Step observe(int64_t now, const Facts& f) {
        Step s;
        if (phase_ == Phase::Idle || phase_ == Phase::Released || phase_ == Phase::Ended) return s;
        mark(Event::RegistrySeen, f.registryAppSeen, now, s);
        mark(Event::ProcessSeen, f.processSeen, now, s);
        mark(Event::WindowSeen, f.windowSeen, now, s);
        const bool started = f.registryAppSeen || f.processSeen || f.windowSeen;
        if (phase_ == Phase::Started) return s;
        if (started) {
            started_ = true;
            if (phase_ == Phase::Stalled && raised_) release(s, ReleaseReason::TitleStarted, Phase::Released);
            else phase_ = Phase::Started;   // includes a stall that never found a window: nothing to put back
            return s;
        }
        if (phase_ == Phase::Watching) {
            if (f.updating) { t0_ = now; return s; }   // an update before the title runs can take as long as it takes
            if (now - t0_ < t_.stallAfterMs) return s;
            phase_ = Phase::Stalled;
            stalledAt_ = now;
            note(Event::Stalled, now, s);
            s.dropCover = true;
            // Fall through to the first window decision in this same observation.
        }
        if (f.newSteamWindow) {
            s.raise = true;
            if (!raised_) note(Event::Raised, now, s);
            raised_ = true;
            raisedAt_ = now;
            return s;
        }
        if (!raised_) {
            if (!toasted_ && f.steamWindows == 0) { toasted_ = true; s.toast = true; }
            return s;
        }
        if (f.steamWindows == 0) release(s, ReleaseReason::SteamWindowClosed, Phase::Released);
        else if (f.xmbForeground && now - raisedAt_ >= t_.returnGraceMs) release(s, ReleaseReason::UserReturned, Phase::Released);
        return s;
    }

    // The launch is over (title running or stopped, wait expired, another launch): nothing is held any longer.
    Step end() {
        Step s;
        if (phase_ == Phase::Stalled && raised_) release(s, ReleaseReason::LaunchEnded, Phase::Ended);
        else if (phase_ != Phase::Idle) phase_ = Phase::Ended;
        return s;
    }

private:
    static constexpr int kEvents = 5;
    static int index(Event e) {
        unsigned v = static_cast<unsigned>(e);
        int i = 0;
        while (v > 1) { v >>= 1; ++i; }
        return i;
    }
    void note(Event e, int64_t now, Step& s) {
        const int i = index(e);
        if (seenAt_[i] >= 0) return;
        seenAt_[i] = now - beginAt_;
        s.events |= static_cast<unsigned>(e);
    }
    void mark(Event e, bool seen, int64_t now, Step& s) { if (seen) note(e, now, s); }
    void release(Step& s, ReleaseReason why, Phase next) {
        s.release = true;
        s.releaseReason = why;
        phase_ = next;
    }

    Timing t_;
    Phase phase_ = Phase::Idle;
    int64_t t0_ = 0, beginAt_ = 0, stalledAt_ = 0, raisedAt_ = 0;
    int64_t seenAt_[kEvents] = {-1, -1, -1, -1, -1};
    bool started_ = false, raised_ = false, toasted_ = false;
};

// ---- Which of Steam's windows ---------------------------------------------------------------------------------------
struct WindowFacts {
    uint64_t hwnd = 0;
    uint32_t pid = 0;
    std::string className;
    std::string title;
    bool visible = false;        // WS_VISIBLE (a minimised window is still visible)
    bool owned = false;          // has an owner window: a dialog of another Steam window
    bool toolWindow = false;     // WS_EX_TOOLWINDOW
    bool cloaked = false;        // DWM-cloaked (a window on another virtual desktop or hidden by the shell)
    bool hiddenByUs = false;     // the XMB's own sweep hid it earlier in this launch (steam_hidden.h)
    int width = 0, height = 0;
};

namespace detail {
inline bool startsWith(const std::string& s, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) if (i >= s.size() || s[i] != prefix[i]) return false;
    return true;
}
inline bool plumbing(const WindowFacts& w) {
    // Windows every Windows process and every Chromium helper owns: never what the owner is waited on for.
    for (const char* prefix : {"MSCTFIME", "IME", "GDI+", "CicMarshal", "Chrome_SystemMessageWindow", "CEF-OSC", "tooltips_class", "SysShadow"})
        if (startsWith(w.className, prefix)) return true;
    return false;
}
}  // namespace detail

// The windows to bring forward, best first: only windows owned by one of `pids` (steam.exe, steamwebhelper.exe), not
// cloaked, not Windows/Chromium plumbing, large enough to be a dialog. Visible windows come first, a dialog that has
// a title before a titled main window before an untitled owned dialog; a window the XMB's own sweep hid is a last
// resort (taken only when nothing visible qualifies). Raising them in reverse puts the best one on top.
inline std::vector<uint64_t> selectWindows(const std::vector<WindowFacts>& windows, const std::vector<uint32_t>& pids) {
    constexpr int kMinW = 120, kMinH = 80;
    struct Ranked { int rank; size_t order; uint64_t hwnd; };
    std::vector<Ranked> visible, hidden;
    for (size_t i = 0; i < windows.size(); ++i) {
        const WindowFacts& w = windows[i];
        if (!w.hwnd || std::find(pids.begin(), pids.end(), w.pid) == pids.end()) continue;
        if (w.cloaked || detail::plumbing(w) || w.width < kMinW || w.height < kMinH) continue;
        const bool titled = !w.title.empty();
        if (!titled && (w.toolWindow || !w.owned)) continue;   // untitled and not a dialog: Chromium's surface or the overlay
        if (titled && w.toolWindow && !w.owned) continue;
        const int rank = titled ? (w.owned ? 0 : 1) : 2;
        if (w.visible) visible.push_back({rank, i, w.hwnd});
        else if (w.hiddenByUs && titled) hidden.push_back({rank, i, w.hwnd});
    }
    std::vector<Ranked>& use = visible.empty() ? hidden : visible;
    std::stable_sort(use.begin(), use.end(), [](const Ranked& a, const Ranked& b) { return a.rank != b.rank ? a.rank < b.rank : a.order < b.order; });
    std::vector<uint64_t> out;
    for (const auto& r : use) out.push_back(r.hwnd);
    return out;
}

}  // namespace xmb::steamstall

#pragma once
// When a title's launch command runs relative to the game-boot animation (audit/GAME-LAUNCH-OVERLAP.md). Pure: no Qt, no
// Win32, the clock is passed in (ms), so every path is driven by tests/launch_plan_tests.cpp.
//
// Before: Open -> anim_gameboot (2.8 s) -> launch command -> the title takes ~40 s to show. The animation and the title's
// start-up were strictly sequential. Overlap: for a Steam title with the launch cover in use, the launch command runs at the
// moment Open is committed, while the animation plays; the cover stays armed (invisible) until the animation ends or is
// skipped, and is opaque before any title window can be on screen.
//
// A launch cannot be cancelled once the command ran (the title is Steam's by then). So in Overlap mode a press during the
// animation only ever skips the animation (after 0.4 s, as before); it never launches and never withdraws the launch.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace xmb::launchplan {

enum class Mode {
    AfterAnimation,   // the old order: the command runs when the animation ends or is skipped
    Overlap           // the command runs at commit; the animation and the cover hide its start-up
};

inline const char* modeName(Mode m) { return m == Mode::Overlap ? "overlap" : "after-animation"; }

struct Inputs {
    bool steam = false;                    // Overlap is for Steam titles only (RPCS3 / imported games keep the old order)
    bool coverEnabled = false;             // without the cover nothing hides the title's window over the animation
    bool animationAvailable = true;        // false: no animation runs (XMB_NO_GAMEBOOT=1, held for a capture, no assets)
    bool afterAnimationRequested = false;  // XMB_LAUNCH_AFTER_BOOT_ANIM=1: the A/B switch back to the old order
};

inline Mode choose(const Inputs& in) {
    if (in.afterAnimationRequested || !in.steam || !in.coverEnabled || !in.animationAvailable) return Mode::AfterAnimation;
    return Mode::Overlap;
}

// XMB_LAUNCH_AFTER_BOOT_ANIM: any non-zero integer restores the old sequential behaviour.
inline bool afterAnimationRequested(const std::string& value) {
    if (value.empty()) return false;
    bool nonZero = false;
    for (const char c : value) {
        if (c < '0' || c > '9') return false;
        if (c != '0') nonZero = true;
    }
    return nonZero;
}

// What the owner of the sequence has to do now.
struct Step {
    bool accepted = true;       // commit() only: false = a sequence is already in flight, nothing was started
    bool launch = false;        // run the launch command now
    bool revealCover = false;   // the animation is over: the armed cover goes opaque now
    bool animationEnded = false;
};

// One Open: from commit to the end (or skip) of the animation. The launch command is issued at most once per commit.
class Sequence {
public:
    static constexpr int64_t animationMs = 2800;   // anim_gameboot's Finished event (coldboot.h GameBoot, TRACED)
    static constexpr int64_t skipAfterMs = 400;    // the press that chose the title (a held Enter repeats) is not a skip

    bool busy() const { return busy_; }
    int launches() const { return launches_; }
    int refused() const { return refused_; }

    Step commit(Mode mode) {
        Step s;
        if (busy_) { s.accepted = false; ++refused_; return s; }   // a second Open while the first plays is not a second launch
        busy_ = true; mode_ = mode;
        launched_ = false;
        if (mode == Mode::Overlap) { s.launch = true; launched_ = true; ++launches_; }
        return s;
    }
    // A press while the animation plays, sinceCommitMs after the commit.
    Step press(int64_t sinceCommitMs) {
        if (!busy_ || sinceCommitMs < skipAfterMs) return {};
        return end();
    }
    // The Finished timer, or a skip.
    Step end() {
        Step s;
        if (!busy_) return s;
        busy_ = false; s.animationEnded = true;
        if (mode_ == Mode::Overlap) s.revealCover = true;
        else if (!launched_) { s.launch = true; launched_ = true; ++launches_; }
        return s;
    }

private:
    bool busy_ = false, launched_ = false;
    Mode mode_ = Mode::AfterAnimation;
    int launches_ = 0, refused_ = 0;
};

// A title window that shows up before the animation ends. Going black there cut the animation off mid-play (2026-12-06
// launch recordings: 0.6-4 s of black instead of the logo), so the XMB's own window is held above the title instead and
// the animation plays out; the cover goes opaque when it ends, as it does without an early window. An exclusive-fullscreen
// title owns the display, so nothing can sit above it: the cover goes opaque at once, as before (DESIGN CHOICE).
enum class EarlyWindow { None, HoldXmbAbove, Reveal };
inline EarlyWindow earlyWindow(bool armed, bool titleWindowUsable, bool exclusive, bool canHoldAbove) {
    if (!armed || !titleWindowUsable) return EarlyWindow::None;
    return exclusive || !canHoldAbove ? EarlyWindow::Reveal : EarlyWindow::HoldXmbAbove;
}
inline bool revealEarly(bool armed, bool titleWindowUsable) { return earlyWindow(armed, titleWindowUsable, true, false) == EarlyWindow::Reveal; }

// The `launch-timing:` log: ms offsets from the press that committed the title. The first mark of an event wins.
class Timeline {
public:
    enum class Event { Press, LaunchCommand, AnimationEnd, CoverOpaque, WindowSeen };
    void reset(Mode mode) { marks_.fill(unset); mode_ = mode; }
    bool mark(Event e, int64_t ms) {
        auto& slot = marks_[static_cast<size_t>(e)];
        if (slot != unset) return false;
        slot = ms < 0 ? 0 : ms;
        return true;
    }
    bool has(Event e) const { return marks_[static_cast<size_t>(e)] != unset; }
    int64_t at(Event e) const { return marks_[static_cast<size_t>(e)]; }
    // How much earlier than the end of the animation the command ran (the saving); 0 when it ran at or after the end.
    int64_t leadMs() const {
        if (!has(Event::LaunchCommand) || !has(Event::AnimationEnd)) return 0;
        const int64_t d = at(Event::AnimationEnd) - at(Event::LaunchCommand);
        return d > 0 ? d : 0;
    }
    std::string line() const {
        std::string s = std::string("launch-timing: mode=") + modeName(mode_);
        const auto put = [&](const char* name, Event e) {
            s += ' '; s += name; s += '=';
            s += has(e) ? std::to_string(at(e)) : std::string("-");
        };
        put("press", Event::Press); put("launchCommand", Event::LaunchCommand); put("animationEnd", Event::AnimationEnd);
        put("coverOpaque", Event::CoverOpaque); put("windowSeen", Event::WindowSeen);
        s += " launchLeadMs=" + std::to_string(leadMs());
        return s;
    }

private:
    static constexpr int64_t unset = -1;
    std::array<int64_t, 5> marks_{unset, unset, unset, unset, unset};
    Mode mode_ = Mode::AfterAnimation;
};

// ---- Activating the title window ---------------------------------------------------------------------------------
// A game that starts without focus can come up windowed (it goes fullscreen once it has focus). When the launched title top-level
// window is first seen, the shell activates it and retries for a few seconds while the foreground is not the game. It never takes
// the foreground from a dialog the Steam stall logic raised, and stops when the owner brought the in-game XMB up.
struct ActivationTiming {
    int64_t retryEveryMs = 500;
    int64_t totalMs = 5000;     // from the window first sighting, extended by the time a Steam dialog was held
    int maxAttempts = 10;
};
struct ActivationFacts {
    bool windowAlive = true;      // the title window still exists
    bool gameForeground = false;  // the foreground window belongs to the title process
    bool inGameXmb = false;       // the owner returned to the XMB on purpose (the in-game XMB is up)
    bool dialogHeld = false;      // the stall logic holds a raised Steam dialog: the foreground is that dialog
    bool titleEnded = false;
};
enum class ActivationAction { Wait, Activate, Done };
struct ActivationDecision {
    ActivationAction action = ActivationAction::Wait;
    const char* why = "";   // for Done: why it stopped
    int attempt = 0;        // Activate: 1-based; Done: attempts made
};
class Activation {
public:
    explicit Activation(ActivationTiming t = {}) : t_(t) {}
    bool running() const { return running_; }
    int attempts() const { return attempts_; }
    // The title window was seen (first sighting only; later calls while running or after finishing are ignored).
    void begin(int64_t now) {
        if (running_ || finished_) return;
        running_ = true; nextAt_ = now; deadline_ = now + t_.totalMs; last_ = now;
    }
    ActivationDecision tick(int64_t now, const ActivationFacts& f) {
        ActivationDecision d;
        if (!running_) return d;
        const int64_t dt = now - last_;
        last_ = now;
        if (f.titleEnded || !f.windowAlive) return stop(f.titleEnded ? "the title ended" : "the window is gone");
        if (f.inGameXmb) return stop("the owner returned to the XMB");
        if (f.gameForeground) return stop(attempts_ ? "the game window holds the foreground" : "the game window already held the foreground");
        if (f.dialogHeld) {   // a Steam dialog the owner has to answer keeps the foreground; the time it is held does not count
            deadline_ += dt; if (nextAt_ < now) nextAt_ = now;
            return d;
        }
        if (now >= deadline_ || attempts_ >= t_.maxAttempts) return stop("gave up, the game window never took the foreground");
        if (now >= nextAt_) { ++attempts_; nextAt_ = now + t_.retryEveryMs; d.action = ActivationAction::Activate; d.attempt = attempts_; }
        return d;
    }
private:
    ActivationDecision stop(const char* why) {
        running_ = false; finished_ = true;
        ActivationDecision d; d.action = ActivationAction::Done; d.why = why; d.attempt = attempts_;
        return d;
    }
    ActivationTiming t_;
    bool running_ = false, finished_ = false;
    int attempts_ = 0;
    int64_t nextAt_ = 0, deadline_ = 0, last_ = 0;
};

}  // namespace xmb::launchplan

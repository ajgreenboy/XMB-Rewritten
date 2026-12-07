// Launch ordering (src/launch_plan.h, audit/GAME-LAUNCH-OVERLAP.md): the mode choice, the one-launch guarantee, the skip rules
// and the timing log, on a fake clock.
#include "launch_plan.h"
#include <cstdio>
#include <string>
using namespace xmb::launchplan;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    {   // choose(): Overlap only for a Steam title with the cover, an animation and no A/B switch.
        Inputs in; in.steam = true; in.coverEnabled = true;
        CHECK(choose(in) == Mode::Overlap);
        Inputs a = in; a.afterAnimationRequested = true; CHECK(choose(a) == Mode::AfterAnimation);
        Inputs b = in; b.steam = false; CHECK(choose(b) == Mode::AfterAnimation);
        Inputs c = in; c.coverEnabled = false; CHECK(choose(c) == Mode::AfterAnimation);
        Inputs d = in; d.animationAvailable = false; CHECK(choose(d) == Mode::AfterAnimation);
        CHECK(choose(Inputs{}) == Mode::AfterAnimation);
    }
    {   // The env switch.
        CHECK(!afterAnimationRequested("")); CHECK(!afterAnimationRequested("0")); CHECK(!afterAnimationRequested("00"));
        CHECK(afterAnimationRequested("1")); CHECK(afterAnimationRequested("2")); CHECK(!afterAnimationRequested("yes"));
    }
    {   // After-animation: nothing at commit, one launch at the end, none after.
        Sequence s;
        const Step c = s.commit(Mode::AfterAnimation);
        CHECK(c.accepted && !c.launch && s.busy());
        CHECK(!s.press(100).launch && !s.press(399).animationEnded && s.busy());   // the press that chose the title
        const Step e = s.press(400);
        CHECK(e.launch && e.animationEnded && !e.revealCover && !s.busy());
        CHECK(!s.end().launch && !s.press(5000).launch);   // the Finished timer firing after a skip
        CHECK(s.launches() == 1);
    }
    {   // Overlap: the command at commit, the animation end only reveals the cover, still one launch.
        Sequence s;
        const Step c = s.commit(Mode::Overlap);
        CHECK(c.accepted && c.launch && !c.revealCover);
        CHECK(!s.press(10).animationEnded && !s.press(399).launch);
        const Step e = s.end();
        CHECK(!e.launch && e.revealCover && e.animationEnded && !s.busy());
        CHECK(!s.end().revealCover && s.launches() == 1);
    }
    {   // Overlap, skipped by a press after 0.4 s: the cover is revealed at once, no second launch, however often it is pressed.
        Sequence s;
        s.commit(Mode::Overlap);
        const Step k = s.press(450);
        CHECK(k.revealCover && !k.launch);
        for (int i = 0; i < 20; ++i) { CHECK(!s.press(500 + i * 10).launch); CHECK(!s.end().launch); }
        CHECK(s.launches() == 1);
    }
    {   // Repeated Open while the animation plays: refused, never a second launch (both modes).
        for (const Mode m : {Mode::Overlap, Mode::AfterAnimation}) {
            Sequence s;
            CHECK(s.commit(m).accepted);
            for (int i = 0; i < 10; ++i) { const Step again = s.commit(m); CHECK(!again.accepted && !again.launch); }
            CHECK(s.refused() == 10);
            s.end();
            CHECK(s.launches() == 1);
        }
    }
    {   // A new Open after the sequence ended is a new sequence: one more launch each.
        Sequence s;
        s.commit(Mode::Overlap); s.end();
        CHECK(s.commit(Mode::Overlap).launch); s.end();
        CHECK(s.commit(Mode::AfterAnimation).accepted); CHECK(s.end().launch);
        CHECK(s.launches() == 3);
    }
    {   // A press with no sequence does nothing.
        Sequence s;
        CHECK(!s.press(1000).animationEnded && !s.end().animationEnded && s.launches() == 0);
    }
    {   // An early window reveals an armed cover; a window without an armed cover, or an armed cover without a window, does not.
        CHECK(revealEarly(true, true)); CHECK(!revealEarly(true, false)); CHECK(!revealEarly(false, true));
    }
    {   // An early non-exclusive window holds the XMB above it so the animation plays out; exclusive or no hold: black at once.
        CHECK(earlyWindow(true, true, false, true) == EarlyWindow::HoldXmbAbove);
        CHECK(earlyWindow(true, true, true, true) == EarlyWindow::Reveal);
        CHECK(earlyWindow(true, true, false, false) == EarlyWindow::Reveal);
        CHECK(earlyWindow(false, true, false, true) == EarlyWindow::None);
        CHECK(earlyWindow(true, false, false, true) == EarlyWindow::None);
    }
    {   // The timing log: offsets from the press, first mark wins, lead = animation end - command.
        Timeline t; t.reset(Mode::Overlap);
        CHECK(t.mark(Timeline::Event::Press, 0)); CHECK(t.mark(Timeline::Event::LaunchCommand, 35));
        CHECK(!t.mark(Timeline::Event::LaunchCommand, 99));
        CHECK(t.line() == "launch-timing: mode=overlap press=0 launchCommand=35 animationEnd=- coverOpaque=- windowSeen=- launchLeadMs=0");
        t.mark(Timeline::Event::AnimationEnd, 2800); t.mark(Timeline::Event::CoverOpaque, 2803); t.mark(Timeline::Event::WindowSeen, 41000);
        CHECK(t.leadMs() == 2765);
        CHECK(t.line() == "launch-timing: mode=overlap press=0 launchCommand=35 animationEnd=2800 coverOpaque=2803 windowSeen=41000 launchLeadMs=2765");
        Timeline o; o.reset(Mode::AfterAnimation);
        o.mark(Timeline::Event::Press, 0); o.mark(Timeline::Event::AnimationEnd, 2800); o.mark(Timeline::Event::CoverOpaque, 2805); o.mark(Timeline::Event::LaunchCommand, 2830);
        CHECK(o.leadMs() == 0);
        CHECK(o.line().find("mode=after-animation") != std::string::npos);
        t.reset(Mode::Overlap); CHECK(!t.has(Timeline::Event::Press));
    }
    {   // Activation: the first sighting activates at once, retries every 500 ms, stops at the foreground.
        Activation a;
        CHECK(a.tick(0, {}).action == ActivationAction::Wait && !a.running());   // not begun
        a.begin(1000);
        auto d = a.tick(1000, {});
        CHECK(d.action == ActivationAction::Activate && d.attempt == 1);
        CHECK(a.tick(1200, {}).action == ActivationAction::Wait);
        d = a.tick(1500, {});
        CHECK(d.action == ActivationAction::Activate && d.attempt == 2);
        ActivationFacts fg; fg.gameForeground = true;
        d = a.tick(1600, fg);
        CHECK(d.action == ActivationAction::Done && d.attempt == 2);
        CHECK(a.tick(2000, {}).action == ActivationAction::Wait && !a.running());
        a.begin(3000);   // a finished activation is not restarted by a later sighting
        CHECK(!a.running());
    }
    {   // Already foreground: no attempt at all.
        Activation a; a.begin(0);
        ActivationFacts fg; fg.gameForeground = true;
        const auto d = a.tick(0, fg);
        CHECK(d.action == ActivationAction::Done && d.attempt == 0 && a.attempts() == 0);
    }
    {   // Never takes the foreground: gives up after ~5 s, never more than 10 attempts.
        Activation a; a.begin(0);
        int activations = 0; bool done = false; int64_t doneAt = -1;
        for (int64_t t = 0; t <= 8000 && !done; t += 100) {
            const auto d = a.tick(t, {});
            if (d.action == ActivationAction::Activate) ++activations;
            if (d.action == ActivationAction::Done) { done = true; doneAt = t; }
        }
        CHECK(done && doneAt >= 4500 && doneAt <= 5100);   // ten attempts take 4.5 s
        CHECK(activations == 10);
    }
    {   // A Steam dialog the stall logic holds: no attempt while held, and the held time is not counted.
        Activation a; a.begin(0);
        CHECK(a.tick(0, {}).action == ActivationAction::Activate);
        ActivationFacts held; held.dialogHeld = true;
        for (int64_t t = 100; t <= 9000; t += 100) CHECK(a.tick(t, held).action == ActivationAction::Wait);
        CHECK(a.running());
        CHECK(a.tick(9100, {}).action == ActivationAction::Activate);   // released: it tries again at once
    }
    {   // The owner opened the in-game XMB, the window is gone, the title ended: stop without another attempt.
        for (int i = 0; i < 3; ++i) {
            Activation a; a.begin(0); a.tick(0, {});
            ActivationFacts f; if (i == 0) f.inGameXmb = true; if (i == 1) f.windowAlive = false; if (i == 2) f.titleEnded = true;
            const auto d = a.tick(600, f);
            CHECK(d.action == ActivationAction::Done && a.attempts() == 1);
        }
    }
    std::printf(failures ? "launch plan tests: %d FAILED\n" : "launch plan tests: all passed\n", failures);
    return failures ? 1 : 0;
}

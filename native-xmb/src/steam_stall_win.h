#pragma once
// The window work for a stalled Steam launch (steam_stall.h decides, this acts). Plain Win32 and std, no Qt, so the
// stand-in test drives exactly the code the shell runs. Every call is a no-op returning empty/false off Windows.
#include "steam_stall.h"
#include <cstdint>
#include <string>
#include <vector>

namespace xmb::steamstall {

// Every top-level window owned by one of `pids`, visible or not, as facts for selectWindows(). `hiddenByUs` lists
// window handles the XMB's own sweep hid (they are flagged so selectWindows() can use them as a last resort).
std::vector<WindowFacts> enumerateWindows(const std::vector<uint32_t>& pids, const std::vector<uint64_t>& hiddenByUs = {});

// What lowerXmb() changed, so restoreXmb() can undo exactly that.
struct XmbState {
    bool wasTopmost = false;
    bool lowered = false;
};
// Takes the XMB window out of the topmost band (the fullscreen XMB, or the in-game XMB while a title is up, can be
// topmost and would otherwise stay over Steam's window). Does not minimise it and does not change its size.
XmbState lowerXmb(uint64_t xmbHwnd);
// Brings the windows forward (restoring minimised ones, re-showing hidden ones), `windows[0]` ending up on top and
// holding the foreground. Uses the documented thread-input attach for the foreground lock; nothing is injected.
// Returns the number of windows that were brought forward; `foreground` is set to whether windows[0] holds the foreground.
int raiseWindows(const std::vector<uint64_t>& windows, bool* foreground = nullptr);
// Puts the XMB's topmost state back (when lowerXmb() took it away). Foreground and input are the caller's job
// (bringWindowForward), which also gives the XMB's view focus.
void restoreXmb(uint64_t xmbHwnd, const XmbState& state);

// Facts for the log and the tests.
bool isForeground(uint64_t hwnd);
bool belongsToForegroundProcess(uint32_t pid);
// The foreground window owner and title, for the activation log.
struct ForegroundInfo { uint32_t pid = 0; std::string title; };
ForegroundInfo foregroundInfo();
// Activates one window of a launched title: restore if minimised, raise, SetForegroundWindow through the thread-input attach.
// Returns whether it holds the foreground afterwards.
bool activateWindow(uint64_t hwnd);
bool isAbove(uint64_t upper, uint64_t lower);   // z-order among top-level windows: is `upper` in front of `lower`

}  // namespace xmb::steamstall

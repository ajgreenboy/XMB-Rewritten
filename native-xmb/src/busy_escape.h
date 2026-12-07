#pragma once
#include <QtGlobal>

namespace xmb::padonly {
// The busy page blocks Circle (the console has no way out of page_busy). A hung network call would therefore trap
// a controller-only user for good, so after this long Circle abandons the wait and leaves the page.
constexpr qint64 kBusyEscapeMs = 30000;

inline bool busyEscapeDue(bool busyPage, bool messageUp, bool clockRunning, qint64 elapsedMs) {
    return busyPage && !messageUp && clockRunning && elapsedMs >= kBusyEscapeMs;
}
}  // namespace xmb::padonly

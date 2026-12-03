// Run-time access to the firmware's own UI wording for code that has no Assets& in scope (host, clients,
// trophies, themes, diagnostics). Header-only on purpose: the unit test executables compile some of those
// sources without assets.cpp, so firmwareText must not need it. With no source registered (tests, CLI tools,
// before main.cpp has built Assets) it returns the fallback, which is our own original wording.
#pragma once
#include <QString>
#include <atomic>

namespace xmb {

using FirmwareTextFn = QString (*)(const char* container, const char* key, const QString& fallback);

inline std::atomic<FirmwareTextFn>& firmwareTextHook() {
    static std::atomic<FirmwareTextFn> hook{nullptr};
    return hook;
}

// Thread-safe: the registered source serialises its lookups, so worker threads may call this freely.
inline QString firmwareText(const char* container, const char* key, const QString& fallback) {
    if (const FirmwareTextFn fn = firmwareTextHook().load(std::memory_order_acquire)) return fn(container, key, fallback);
    return fallback;
}

}  // namespace xmb

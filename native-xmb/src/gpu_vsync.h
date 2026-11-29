// Force VSync (NVIDIA): the pure half of the xmb-gpu-profile helper and of the XMB's "Force VSync (NVIDIA)" row.
//
// Nothing here touches the driver, the file system or Qt, so every rule is unit-tested (tests/gpu_vsync_tests.cpp):
//   - the command line of xmb-gpu-profile.exe,
//   - how a driver reading becomes a state ("On", "Application default", ...),
//   - the restore record that lets `set-vsync default` put back exactly what was there before,
//   - the JSON the helper prints for `status --json` and the app reads back.
// The driver half (NVAPI Driver Settings, loaded from nvapi64.dll) is gpu_vsync_nvapi.cpp.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace xmb::gpuvsync {

// Setting id and values, as NVIDIA's public headers define them (third_party/nvapi/NvApiDriverSettings.h:
// VSYNCMODE_ID and the EValues_VSYNCMODE enum). gpu_vsync_tests.cpp compares each one with that header.
constexpr std::uint32_t kSettingVsyncMode = 0x00A879CF;
constexpr std::uint32_t kVsyncPassive = 0x60925292;   // VSYNCMODE_PASSIVE: the application decides (the driver default)
constexpr std::uint32_t kVsyncForceOff = 0x08416747;  // VSYNCMODE_FORCEOFF
constexpr std::uint32_t kVsyncForceOn = 0x47814940;   // VSYNCMODE_FORCEON
constexpr std::uint32_t kVsyncFlipInterval2 = 0x32610244;
constexpr std::uint32_t kVsyncFlipInterval3 = 0x71271021;
constexpr std::uint32_t kVsyncFlipInterval4 = 0x13245256;
constexpr std::uint32_t kVsyncVirtual = 0x18888888;
// True for the seven values the driver defines. A restore record naming anything else is refused, so a damaged or
// planted record can never make the helper write an arbitrary number into the profile.
bool isKnownVsyncValue(std::uint32_t value);

// What the global profile's VSync mode amounts to.
enum class State { On, Default, Off, Other, Unavailable };

// userSet is true when the profile holds a value somebody wrote (NVDRS_SETTING::isCurrentPredefined == 0); false means
// the driver's own predefined value is in effect. Only an explicit Force on is On: an explicit Application-controlled
// value is the same as the default for every game.
State stateFromReading(bool userSet, std::uint32_t value);
const char* stateName(State state);    // "on", "default", "off", "other", "unavailable" (the JSON value)
const char* stateLabel(State state);   // "On", "Application default", "Force off", "Other", "Not available" (the XMB row)
std::optional<State> stateFromName(const std::string& name);
std::string valueHex(std::uint32_t value);   // "0x47814940"

// Process exit codes of xmb-gpu-profile.exe. The app and the audit read them, so they are part of the interface.
enum class ExitCode : int {
    Ok = 0,
    Usage = 1,        // unknown command, missing or extra argument
    NoDriver = 2,     // nvapi64.dll is not there, or it reports no NVIDIA GPU: nothing was touched
    DriverError = 3,  // NVAPI refused (the message carries NVAPI's own text); nothing was left half-written
    NeedsAdmin = 4,   // the change needs an elevated process (checked before the record or the driver is written)
    RecordError = 5,  // the restore record could not be written, or is unreadable; the driver was not changed
};

// What a person is told when the elevated helper (which has no console to print on) exits with this code.
std::string exitCodeText(int code);

// --- The command line ----------------------------------------------------------------------------------------------
enum class Command { None, Help, Get, Status, SetVsync };
enum class Target { None, On, Default };

struct Args {
    Command command = Command::None;
    Target target = Target::None;   // set-vsync only
    bool json = false;              // status only
    std::string dataDir;            // --data-dir: where the restore record lives; empty = the default
    std::string error;              // non-empty: the command line is wrong, and this says why
};
// args excludes the program name. Arguments are UTF-8.
Args parseArgs(const std::vector<std::string>& args);
std::string usageText();

// The arguments the app passes when it launches the helper elevated. Built here so a test pins them: no free text, no
// user input, nothing but fixed words (and, for a portable layout, a data directory the app chose).
std::string elevatedArguments(Target target, const std::string& dataDir);

// --- What the driver says ------------------------------------------------------------------------------------------
struct Status {
    bool available = false;        // a NVIDIA driver answered
    State state = State::Unavailable;
    bool userSet = false;
    std::uint32_t value = 0;       // the mode value in effect (valid when available)
    std::string profile;           // the global profile's name (usually "Base Profile")
    std::string driver;            // "610.60"
    bool elevated = false;         // this helper process is elevated
    bool restorePending = false;   // a restore record exists: `set-vsync default` would put something back
    int exitCode = 0;              // the code the helper exits with
    std::string message;           // the one-line explanation printed for a person
};
std::string statusJson(const Status& status);
std::optional<Status> parseStatusJson(const std::string& text);
std::string statusText(const Status& status);   // the human form `get` and `status` print

// --- The restore record --------------------------------------------------------------------------------------------
// Written BEFORE the driver is changed, deleted after a restore. `previousUserSet` false means the driver's predefined
// value was in effect, so restoring deletes the user value instead of writing one.
struct Record {
    std::uint32_t settingId = kSettingVsyncMode;
    std::string profile;
    bool previousUserSet = false;
    std::uint32_t previousValue = 0;   // meaningful only when previousUserSet, and kept for the log otherwise
    std::uint32_t wrote = 0;           // the value `set-vsync on` wrote (Force on)
    std::string writtenAt;             // ISO-8601 UTC, for a person reading the file
};
std::string recordJson(const Record& record);
std::optional<Record> parseRecord(const std::string& text);

// What `set-vsync default` does, given the record and what the profile holds now.
struct RestorePlan {
    enum class Kind {
        WriteValue,       // put previousValue back
        DeleteSetting,    // there was no user value before: remove ours so the driver's value applies again
        AlreadyRestored,  // the profile already holds what the record says was there
        ChangedSince,     // somebody changed the setting after us: leave their value alone, drop the record
    } kind = Kind::ChangedSince;
    std::uint32_t value = 0;
};
RestorePlan planRestore(const Record& record, bool currentUserSet, std::uint32_t currentValue);

// What `set-vsync on` does, given the existing record (if any) and what the profile holds now.
struct ApplyPlan {
    enum class Kind {
        AlreadyOn,   // Force on is already in place and our record explains it: nothing to write
        Write,       // write Force on, after recording the current reading
    } kind = Kind::Write;
    bool keepRecord = false;   // AlreadyOn only: the old record stays valid
};
ApplyPlan planApply(const std::optional<Record>& record, bool currentUserSet, std::uint32_t currentValue);

// --- A tiny flat-JSON reader (the record and the status are flat objects of strings, numbers and booleans) -----------
struct JsonFlat {
    struct Field { std::string key; std::string text; enum class Kind { String, Number, Bool, Null } kind = Kind::Null; };
    std::vector<Field> fields;
    const Field* find(const std::string& key) const;
};
std::optional<JsonFlat> parseFlatJson(const std::string& text);   // rejects nesting, arrays and trailing text
std::string jsonEscape(const std::string& text);

}  // namespace xmb::gpuvsync
